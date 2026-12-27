"""Exercise the US 1.01 spatial removal loop on synthetic lists.

Run from the repo root. Pass game_part7.c from a --split 16 build to run
the actual generated function in addition to the pack version checks.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[2]


def check_pack():
    for title in ("PCSE00011", "PCSB00115"):
        pack = ROOT / "packs" / title / "pack.toml"
        for v, cfg in tomllib.loads(pack.read_text(encoding="utf-8"))["versions"].items():
            sites = [s for s in cfg["IHOOKS"].split() if s.endswith(":sh_spatial_members")]
            assert sites == (["0x8130031e:sh_spatial_members"]
                             if (title, v) == ("PCSE00011", "1.01") else [])
            scene = [s for s in cfg["IHOOKS"].split() if s.endswith(":sh_scene_active")]
            assert scene == (["0x81245866:sh_scene_active"]
                             if (title, v) == ("PCSE00011", "1.01") else [])
            actors = [s for s in cfg["IHOOKS"].split() if s.endswith(":sh_actor_flags")]
            assert actors == (["0x812dede8:sh_actor_flags"]
                              if (title, v) == ("PCSE00011", "1.01") else [])
    print("Spatial membership pack settings passed", flush=True)


PRE = r"""
#include "rt.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Check failed at %d: %s\n", __LINE__, #x); exit(1); } } while (0)
enum { WORLD = 0x1000, OBJECT = 0x2000, NODE = 0x3000, ROWS = 0x5000, TOP = 0x8000 };
static uint32_t words[TOP/4], world, moves, releases, split_scene;
int guest_mem_ranges(uint32_t *lo, uint32_t *hi, int max) {
    CHECK(max >= 1);
    if (split_scene) {
        CHECK(max >= 2);
        lo[0] = WORLD; hi[0] = NODE;
        lo[1] = NODE; hi[1] = TOP;
        return 2;
    }
    *lo = WORLD; *hi = TOP;
    return 1;
}
static uint32_t *word(uint32_t a) {
    if (a == 0x816d3e88u) return &world;
    CHECK(a >= WORLD && a < TOP && !(a & 3));
    return &words[a/4];
}
#define RD32(a) (*word(a))
#define WR32(a,v) (*word(a) = (v))
#include "spatial.h"
#define recomp_missed_jump(c,a,t) CHECK(0)
#define recomp_lookup_here(a) ((GuestFn)0)
static void fn_81566bd8(Cpu *c) { releases++; }
void recomp_call_external(Cpu *c, uint32_t target) {
    CHECK(target == 0x81584a4cu && c->r[14] == 0x813003a5u);
    CHECK(c->r[0] >= ROWS && c->r[1] == c->r[0] + 20);
    CHECK(c->r[1] < TOP && !(c->r[2] % 20) && c->r[2] <= TOP - c->r[1]);
    memmove(word(c->r[0]), word(c->r[1]), c->r[2]);
    ++moves;
}
"""

CASES = r"""
static void setup(unsigned n) {
    memset(words, 0, sizeof words);
    world = WORLD; moves = releases = 0;
    WR32(OBJECT + 0x12c, n);
    WR32(WORLD + 0x688, 8);
    for (unsigned i = 0; i < 8; i++) {
        uint32_t cell = NODE + 0x200*i, rows = ROWS + 0x100*i;
        WR32(OBJECT + 0x130 + 4*i, i);
        WR32(WORLD + 0x68c + 4*i, cell);
        WR32(cell + 0x10c, 8);
        WR32(cell + 0x118, 3);
        WR32(cell + 0x11c, rows);
        WR32(rows, 1);
        WR32(rows + 20, OBJECT);
        WR32(rows + 40, 3);
        WR32(rows + 56, 4);
    }
}
static void remove_memberships(void) {
    Cpu cpu = {0};
    cpu.r[0] = world; cpu.r[1] = OBJECT; cpu.r[13] = TOP;
    fn_81300314(&cpu);
    CHECK(cpu.r[13] == TOP && !cpu.stop);
    CHECK(RD32(OBJECT + 0x128) == UINT32_MAX && !RD32(OBJECT + 0x12c));
}
static void test_scene_object(void) {
    Cpu c = {0};
    split_scene = 1;
    c.r[10] = OBJECT;
    *word(OBJECT) = NODE;
    *word(NODE + 0xb8) = 0x1571;
    for (unsigned flags = 0; flags < 16; ++flags) {
        c.r[0] = flags;
        recomp_ihook_sh_scene_active(&c, 0);
        CHECK(c.r[0] == flags);
    }
    *word(NODE + 0xb8) = 0;
    c.r[0] = 0xb;
    recomp_ihook_sh_scene_active(&c, 1);
    CHECK(c.r[0] == 0xb);
    recomp_ihook_sh_scene_active(&c, 0);
    CHECK(c.r[0] == 0xa && c.r[10] == OBJECT && *word(OBJECT) == NODE);
    uint32_t absent[] = {0, TOP - 0xb8, TOP, 1, 0x40a00000u, 0xffffffffu};
    for (unsigned k=0; k<sizeof absent/sizeof absent[0]; ++k) {
        c.r[0]=1; c.r[10]=OBJECT; *word(OBJECT) = absent[k];
        recomp_ihook_sh_scene_active(&c,0);
        CHECK(!c.r[0] && *word(OBJECT) == absent[k]);
        c.r[0]=1; c.r[10]=absent[k];
        recomp_ihook_sh_scene_active(&c,0);
        CHECK(!c.r[0]);
    }
    *word(OBJECT) = NODE; *word(NODE + 0xb8) = 0x1571;
    c.r[0]=1; c.r[10]=OBJECT;
    recomp_ihook_sh_scene_active(&c,0);
    CHECK(c.r[0] == 1 && !c.stop);
    split_scene = 0;
    puts("Scene activity, incomplete methods and recovery passed");
}
static void test_actor_flags(void) {
    Cpu c = {0};
    split_scene = 1;
    c.r[5] = OBJECT;
    *word(OBJECT) = NODE;
    for (unsigned methods = 0; methods < 8; ++methods) {
        *word(NODE) = methods & 1 ? 0x1201 : 0;
        *word(NODE + 0x90) = methods & 2 ? 0x1231 : 0;
        *word(NODE + 0x94) = methods & 4 ? 0x1245 : 0;
        for (unsigned count = 8; count <= 9; ++count) {
            *word(OBJECT + 0x12c) = count;
            for (unsigned flags = 0; flags <= 0x3f; ++flags) {
                unsigned good = (methods & 1) && (methods & (flags & 16 ? 4 : 2)) &&
                                ((flags & 32) || count <= 8);
                c.r[6] = flags;
                recomp_ihook_sh_actor_flags(&c, 6);
                CHECK(c.r[6] == (good ? flags : flags & ~8u));
                CHECK(c.r[5] == OBJECT && *word(OBJECT) == NODE && !c.stop);
            }
        }
    }
    c.r[5] = 0xbeace246; c.r[6] = 0x2b;
    recomp_ihook_sh_actor_flags(&c, 5);
    CHECK(c.r[6] == 0x2b);
    recomp_ihook_sh_actor_flags(&c, 6);
    CHECK(c.r[6] == 0x23);
    c.r[5] = OBJECT; c.r[6] = 0x2b;
    recomp_ihook_sh_actor_flags(&c, 6);
    CHECK(c.r[6] == 0x2b);
    split_scene = 0;
    puts("Passed 1024 actor flag, callback and membership combinations plus recovery");
}
int main(void) {
    test_actor_flags();
    test_scene_object();
    for (unsigned mask = 0; mask < 256; mask++) {
        setup(8);
        unsigned good = 0;
        for (unsigned i = 0; i < 8; i++) {
            if (mask & (1u << i)) WR32(OBJECT + 0x130 + i*4, 99);
            else ++good;
        }
        remove_memberships();
        CHECK(moves == good);
        for (unsigned i = 0; i < 8; i++) {
            unsigned bad = !!(mask & (1u << i));
            CHECK(RD32(NODE + 0x200*i + 0x118) == (bad ? 3 : 2));
            CHECK(RD32(ROWS + 0x100*i + 20) == (bad ? OBJECT : 3));
            CHECK(RD32(ROWS + 0x100*i + 36) == (bad ? 0 : 4));
        }
    }
    setup(0); remove_memberships(); CHECK(!moves);
    setup(1); WR32(NODE + 0x118, 0); remove_memberships(); CHECK(!moves);
    setup(1); WR32(NODE + 0x118, 1); WR32(ROWS, OBJECT);
    remove_memberships(); CHECK(!moves && releases == 1 && !RD32(NODE + 0x118));
    setup(1); WR32(ROWS + 20, 2); remove_memberships(); CHECK(!moves);
    setup(1); WR32(ROWS + 20, 2); WR32(ROWS + 40, OBJECT);
    remove_memberships(); CHECK(moves == 1 && RD32(NODE + 0x118) == 2);
    for (unsigned i = 0; i < 11; i++) {
        setup(1);
        switch (i) {
            case 0: WR32(NODE + 0x11c, 0x816d410c); break;
            case 1: WR32(NODE + 0x118, 9); break;
            case 2: WR32(NODE + 0x10c, UINT32_MAX); break;
            case 3: WR32(NODE + 0x11c, TOP - 4); break;
            case 4: WR32(WORLD + 0x68c, 0); break;
            case 5: WR32(WORLD + 0x68c, TOP - 8); break;
            case 6: WR32(WORLD + 0x688, 0); break;
            case 7: WR32(OBJECT + 0x12c, 9); break;
            case 8: WR32(OBJECT + 0x130, UINT32_MAX); break;
            case 9: world = 0; break;
            case 10: WR32(NODE + 0x11c, ROWS + 1); break;
        }
        remove_memberships();
        CHECK(!moves && !releases && RD32(ROWS + 20) == OBJECT);
    }
    /* Static scene metadata and dynamically allocated records can coexist. */
    split_scene = 1;
    setup(3); remove_memberships(); CHECK(moves == 3);
    setup(3); WR32(NODE + 0x200 + 0x11c, 0x816d410c); remove_memberships();
    CHECK(moves == 2 && RD32(NODE + 0x118) == 2 && RD32(NODE + 0x400 + 0x118) == 2);
    CHECK(RD32(NODE + 0x200 + 0x118) == 3);
    setup(1); WR32(NODE + 0x11c, NODE - 20); remove_memberships(); CHECK(!moves);
    setup(1); WR32(NODE + 0x118, UINT32_MAX); remove_memberships(); CHECK(!moves);
    setup(1); WR32(WORLD + 0x688, UINT32_MAX); remove_memberships(); CHECK(!moves);
    puts("Passed 277 spatial list cases");
    return 0;
}
"""


def run(unit):
    text = Path(unit).read_text(encoding="utf-8")
    fn = text.index("void fn_81300314(Cpu *c) {")
    start = text.rindex("#define RSO ", 0, fn)
    end = text.index("\n}", fn) + 2
    cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
    with tempfile.TemporaryDirectory() as temp:
        src = Path(temp) / "spatial.c"
        exe = src.with_suffix(".exe" if os.name == "nt" else "")
        src.write_text(PRE + text[start:end] + "\n#undef RSO\n#undef RSI\n" + CASES,
                       encoding="utf-8")
        subprocess.run([cc, "-std=c11", "-O2", "-I", ROOT / "recompiler",
                        "-I", ROOT / "runtime/core", "-I", ROOT / "packs/PCSE00011",
                        src, "-o", exe, "-lm"], check=True)
        subprocess.run([exe], check=True, timeout=10)


if __name__ == "__main__":
    check_pack()
    if len(sys.argv) > 1:
        run(sys.argv[1])
    else:
        print("Supply game_part7.c to also exercise the generated removal loop.")
