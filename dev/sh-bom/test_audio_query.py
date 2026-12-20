"""Replay the unresolved audio and rendering calls in #9, #10 and #15."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib


def section(path, start, end):
    text = Path(path).read_text(encoding="utf8")
    first = text.index(start)
    return text[first:text.index(end, first)]


lookup = section("runtime/core/hooks.c", "uint32_t game_addr(", "/* shared by every")
render = section("runtime/core/main.c", "if (addr == 0x7fc00000u", "/* PCSE00011 v1.01, Zone 5.")
guard = render + section("runtime/core/main.c", 'if (addr == c->r[2] && c->r[1] == c->r[13]',
                "/* PCSE00011 #10")
source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {uint32_t r[16];} Cpu;
static int missed;
#define RECOMP_GAME_ADDRS CONFIG
""" + lookup + """
static void unresolved(Cpu *c, uint32_t addr) {
""" + guard + r"""
    missed++;
}
static void check(Cpu c, uint32_t addr, int expect_miss) {
    Cpu saved = c;
    missed = 0;
    unresolved(&c, addr);
    assert(missed == expect_miss && !memcmp(&c, &saved, sizeof c));
}
int main(void) {
    Cpu c = {{0, 0x60450fc0, 0xc2b402, 0, 0, 0, 0xc2b40285,
              [13] = 0x60450fc0, [14] = 0x813cddbb}};
    uint32_t lr = game_addr("optional_query_lr");
    check(c, c.r[2], lr != c.r[14]);
    Cpu room = {{0xc0fbb6d2, 0x60650fc0, 0xc0fbb6d2, 0, 0, 0, 0xc0fbb6d2,
                 [13] = 0x60650fc0, [14] = 0x813cddbb}};
    check(room, room.r[2], lr != room.r[14]);
    room.r[14] = lr;
    check(room, room.r[2], 0);
    room.r[6]++; check(room, room.r[2], 1); room.r[6]--;
    room.r[0]++; check(room, room.r[2], 1); room.r[0]--;
    room.r[1]++; check(room, room.r[2], 1); room.r[1]--;
    room.r[14]++; check(room, room.r[2], 1); room.r[14]--;
    room.r[0] = room.r[2] = room.r[6] = 0x1236c930;
    check(room, room.r[2], 1);
    c.r[14] = lr;
    check(c, c.r[2], 0);
    check(c, c.r[2]+1, 1);
    c.r[1]++; check(c, c.r[2], 1); c.r[1]--;
    c.r[14]++; check(c, c.r[2], 1); c.r[14]--;
    c.r[0] = 0x1236c930;
    check(c, c.r[2], 1);
    c.r[2] = 0x7ef80000;
    check(c, c.r[2], !game_addr("optional_query_bad_target"));
    c.r[2] = 0;
    check(c, 0, 0);
    c = (Cpu){{0x7fc00000, 0x800000ff, 0x23940, 0x23944, 0xd94110dc,
                 0x7fc00000, 0x7fc00000, 0x7fc00000, [13] = 0x10103cf8, [14] = 0x8121f8ff}};
    uint32_t render_lr = game_addr("optional_render_lr");
    assert(render_lr != 0);
    check(c, c.r[0], render_lr != c.r[14]);
    c.r[14] = render_lr;
    check(c, c.r[0], 0);
    check(c, c.r[0]+4, 1);
    c.r[0]++; check(c, 0x7fc00000, 1); c.r[0]--;
    c.r[14] += 2; check(c, c.r[0], 1);
}
"""
cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "audio_query.exe"
    for title in ("PCSE00011", "PCSB00115"):
        pack = tomllib.loads(Path("packs", title, "pack.toml").read_text(encoding="utf8"))
        for version, config in pack["versions"].items():
            test = source.replace("CONFIG", '"' + config["GAME_ADDRS"] + '"')
            subprocess.run([cc, "-x", "c", "-", "-o", exe], input=test.encode(), check=True)
            subprocess.run([exe], check=True)
            print(title, version, "audio and render callback checks passed")
