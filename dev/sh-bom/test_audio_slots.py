"""Exercise the actual PCSE00011 1.01 audio list loops with synthetic data.

Run without arguments to check pack settings. To exercise both loops, pass the
generated C unit containing them (game_part10.c for --split 16).
No game process, sound device or real save is used.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib


ROOT = Path(__file__).resolve().parents[2]


def check_pack():
    expected = {"0x813eaf9e:skip_null_813eaffe", "0x813e9b9e:skip_null_813e9bce",
                "0x813eaf86:sh_voice_end", "0x813e9b8e:sh_voice_end",
                "0x813ef3f0:sh_voice_child"}
    for title in ("PCSE00011", "PCSB00115"):
        path = ROOT / "packs" / title / "pack.toml"
        versions = tomllib.loads(path.read_text(encoding="utf-8"))["versions"]
        assert "1.01" in versions
        for version, config in versions.items():
            sites = set(config["IHOOKS"].split())
            if title == "PCSE00011" and version == "1.01":
                assert expected <= sites
            else:
                assert not expected.intersection(sites)
    print("Audio list pack settings passed", flush=True)


def loop(text, name):
    fn = text.index(f"void fn_{name}(Cpu *c) {{")
    start = text.rindex("#define RSO ", 0, fn)
    end = text.index("\n}", fn) + 2
    return text[start:end] + "\n#undef RSO\n#undef RSI\n"


preamble = r"""
#include "rt.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "Failed: %s\n", #x); exit(1); } } while (0)
#define LIST 0x8232d6ecu
#define DATA 0x2000u
#define OWNER(i) (0x3000u + (i) * 0x100u)
static uint32_t words[0x3000/4], header[10], globals[3];
static uint32_t *word(uint32_t a) {
    CHECK(!(a & 3));
    if (a >= LIST && a < LIST + sizeof header) return header + (a-LIST)/4;
    if (a >= 0x816ee520u && a <= 0x816ee528u) return globals + (a-0x816ee520u)/4;
    if (a < DATA || a >= DATA + sizeof words) {
        fprintf(stderr, "out-of-fixture audio access: %#x\n", a);
        exit(1);
    }
    return words + (a-DATA)/4;
}
#define RD32(a) (*word(a))
#define WR32(a,b) (*word(a) = (b))
#define recomp_lookup_here(a) ((GuestFn)0)
#define recomp_missed_jump(c,a,t) CHECK(0)
#define fn_813ef576(c) CHECK(0)
#define fn_813d2f4c(c) CHECK(0)
#define fn_813ee82e(c) CHECK(0)
#define fn_813d304a(c) CHECK(0)
#define fn_813ee568(c) CHECK(0)

int guest_mem_ranges(uint32_t *lo, uint32_t *hi, int max) {
    *lo = DATA; *hi = DATA + sizeof words; return 1;
}
#define RD8(p) 0
#define usleep(t) ((void)0)
#include "spatial.h"
#include "combat.h"
static unsigned cleaned[5], freed[5], finished;
static unsigned index_of(uint32_t owner) {
    CHECK(owner >= OWNER(0) && owner < OWNER(5) && !(owner & 255));
    return (owner - OWNER(0))/256;
}
static void fn_813ee6fa(Cpu *c) { cleaned[index_of(c->r[0] - 0x10)]++; }
static void fn_8140d428(Cpu *c) { freed[index_of(c->r[1])]++; }
static void fn_813f6d14(Cpu *c) { index_of(c->r[0] - 0xa0); c->r[0] = 0; }
static void fn_813d3874(Cpu *c) { finished++; }
"""

cases = r"""
static void test(unsigned len, unsigned pattern, int shutdown) {
    Cpu cpu = {0};
    cpu.r[13] = 0x5000;
    memset(words, 0, sizeof words);
    memset(header, 0, sizeof header);
    memset(cleaned, 0, sizeof cleaned);
    memset(freed, 0, sizeof freed);
    finished = 0;
    header[0] = DATA;
    header[1] = DATA + len*4;
    header[2] = 5;
    for (unsigned i = 0; i < len; i++) {
        /* 0 empty, 1 expired, 2 playing, 3 pending */
        unsigned state = (pattern >> (2*i)) & 3;
        if (state) WR32(DATA + 4*i, OWNER(i));
        if (state == 2) WR32(OWNER(i) + 0xa4, 1);
        if (state == 3) WR32(OWNER(i) + 0xb4, 1);
    }
    if (shutdown) fn_813e9b80(&cpu);
    else fn_813eaf78(&cpu);
    CHECK(cpu.r[13] == 0x5000 && !cpu.stop);
    CHECK(finished == (unsigned)shutdown && header[0] == DATA);
    unsigned remaining = 0;
    for (unsigned i = 0; i < len; i++) {
        unsigned state = (pattern >> (2*i)) & 3;
        unsigned release = state && (shutdown || state == 1);
        CHECK(cleaned[i] == release && freed[i] == release);
        if (state && !release) {
            CHECK(RD32(DATA + remaining*4) == OWNER(i));
            remaining++;
        }
    }
    CHECK(header[1] == DATA + remaining*4);
}
int main(void) {
    unsigned count = 0;
    for (unsigned len = 0; len <= 5; len++)
        for (unsigned pattern = 0; pattern < (1u << (2*len)); pattern++)
            for (int shutdown = 0; shutdown <= 1; shutdown++) {
                test(len, pattern, shutdown);
                count++;
            }
    /* Nonempty, but no usable array. Never try to remove unrelated sounds. */
    for (int i = 0; i < 6; ++i) {
        Cpu cpu = {0};
        cpu.r[13] = 0x5000;
        header[0] = DATA; header[1] = DATA + 4; header[2] = 5;
        switch (i) {
            case 0: header[0] = 0; header[1] = 0x1ef7f928; break;
            case 1: header[1] = DATA - 4; break;
            case 2: header[1] += 1; break;
            case 3: header[2] = UINT32_MAX; break;
            case 4: header[1] = DATA + 24; break;
            case 5: header[0] += 1; break;
        }
        WR32(DATA, 1);
        uint32_t old_end = header[1];
        fn_813eaf78(&cpu);
        CHECK(header[1] == old_end && RD32(DATA) == 1 && !cpu.stop);
        fn_813e9b80(&cpu);
        CHECK(header[0] == header[1] && !cpu.stop);
        ++count;
    }
    Cpu c = {0};
    c.r[0] = OWNER(0);
    uint32_t candidates[] = {0, 1, 0x4ffc, 0x4000};
    for (int i = 0; i < 4; ++i) {
        c.r[5] = candidates[i];
        WR32(c.r[0] + 4, candidates[i]);
        recomp_ihook_sh_voice_child(&c, 5);
        CHECK(c.r[5] == (i == 3 ? 0x4000 : 0) && RD32(c.r[0] + 4) == c.r[5]);
        ++count;
    }
    printf("Passed %u audio list cases (update and shutdown)\n", count);
    return 0;
}
"""


def main(unit):
    text = Path(unit).read_text(encoding="utf-8")
    source = preamble + loop(text, "813eaf78") + loop(text, "813e9b80") + cases
    headers = ROOT / "recompiler"
    cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "audio_slots.c"
        exe = Path(tmp) / ("audio_slots.exe" if os.name == "nt" else "audio_slots")
        path.write_text(source, encoding="utf-8")
        subprocess.run([cc, "-std=c11", "-O2", "-I", headers,
                        "-I", ROOT / "runtime/core", "-I", ROOT / "packs/PCSE00011",
                        path, "-o", exe, "-lm"], check=True)
        subprocess.run([exe], check=True, timeout=10)


if __name__ == "__main__":
    check_pack()
    if len(sys.argv) > 1:
        main(sys.argv[1])
    else:
        print("Supply game_part10.c to also exercise the generated loops.")
