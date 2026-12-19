"""Run from the repository root with python dev/sh-bom/test_solver.py."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

pack = Path("packs/PCSE00011")
versions = tomllib.loads((pack / "pack.toml").read_text())["versions"]
for version, config in versions.items():
    sites = [s for s in config["IHOOKS"].split() if s.endswith(":sh_solver_entries")]
    assert sites == (["0x81368d08:sh_solver_entries"] if version == "1.00" else [])

hooks = (pack / "hooks.c").read_text()
start = hooks.index("void recomp_ihook_sh_solver_entries(")
source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct { uint32_t r[16]; } Cpu;
static uint32_t mem[1024];
static unsigned writes;
static uint32_t RD32(uint32_t a) {
    /* Reconstruct the observed null target with the reported object value.
     * The log does not say whether the descriptor itself was absent. */
    if (a == 0xde000014) return 0x700;
    assert(a && a < sizeof mem && !(a % 4));
    return mem[a / 4];
}
static void WR32(uint32_t a, uint32_t v) {
    assert(a == 0x104 || (a >= 0x200 && a < 0x220 && !(a % 4)));
    writes++;
    mem[a / 4] = v;
}
""" + hooks[start:hooks.index("\n}", start) + 2] + r"""
int main(void) {
    Cpu c = {0};
    c.r[8] = 0x100;
    mem[0x110/4] = 0x200;
    mem[0x118/4] = 0x220;
    mem[0x314/4] = 0x400;
    mem[0x414/4] = 0x500;
    mem[0x408/4] = 0x111;
    mem[0x508/4] = 0x222;
    uint32_t entries[] = {0xde000000, 0x300, 0, 0x600, 0x400, 0x300, 0xde000000};
    for (int i=0; i<7; i++) mem[0x200/4+i] = entries[i];
    mem[0x21c/4] = 0x1234;
    c.r[1] = mem[0x104/4] = 7;
    recomp_ihook_sh_solver_entries(&c, 1);
    assert(c.r[1] == 3 && RD32(0x104) == 3);
    assert(RD32(0x200)==0x300 && RD32(0x204)==0x400 && RD32(0x208)==0x300);
    assert(RD32(0x21c)==0x1234);
    writes = 0;
    recomp_ihook_sh_solver_entries(&c, 1);
    assert(!writes);
    mem[0x200/4] = 0xde000000;
    c.r[1] = mem[0x104/4] = 1;
    recomp_ihook_sh_solver_entries(&c, 1);
    assert(!c.r[1] && !RD32(0x104));
    writes = 0;
    recomp_ihook_sh_solver_entries(&c, 1);
    c.r[1] = mem[0x104/4] = 9;
    recomp_ihook_sh_solver_entries(&c, 1);
    assert(!writes && c.r[1]==9);
    puts("Solver scratch list tests passed");
}
"""
compiler = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "test_solver.exe"
    subprocess.run([compiler, "-x", "c", "-", "-o", exe], input=source.encode(), check=True)
    subprocess.run([exe], check=True)
