"""Exercise the US 1.01 door texture selection hook with a mock cache."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

pack = Path("packs/PCSE00011")
versions = tomllib.loads((pack / "pack.toml").read_text(encoding="utf8"))["versions"]
for version, config in versions.items():
    assert ("0x812570e8:sh_texture_select" in config["HOOKS"].split()) == (version == "1.01")
text = (pack / "hooks.c").read_text(encoding="utf8")
start = text.index("void recomp_hook_sh_texture_select(")
body = text[start:text.index("\n}", start)+2]
source = r"""
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
typedef struct { uint32_t r[16]; } Cpu;
static uint32_t slot, count=6, builtin=2, table=0x2000, state, data;
static int named;
static uint32_t RD32(uint32_t a) {
    if (a == 0x1004) return slot;
    if (a == 0x81da230c) return count;
    if (a == 0x816cdebc) return builtin;
    if (a == 0x816cdeb4) return table;
    if (a == 0x2000 + 2*0x94 + 0x84) return state;
    assert(a == 0x2000 + 2*0x94 + 0x78);
    return data;
}
static int RD8(uint32_t a) { assert(a==0x1008); return named; }
""" + body + r"""
static void test(int use_default) {
    Cpu c={{0x1000,3}};
    recomp_hook_sh_texture_select(&c);
    assert(c.r[0]==(use_default?0x816cdeb8:0x1000) && c.r[1]==3);
}
int main(void) {
    test(1);
    slot=1; test(0);
    slot=5; test(0);
    slot=6; test(1);
    slot=UINT32_MAX; test(1);
    named=1; test(0); named=0;
    builtin=0; test(0);
    builtin=6; test(0); builtin=2;
    state=1; test(0); data=1; test(1);
    table=0; test(0);
    count=0; test(0);
    Cpu c={{0}}; recomp_hook_sh_texture_select(&c); assert(!c.r[0]);
    c.r[0]=0x816cdeb8; recomp_hook_sh_texture_select(&c); assert(c.r[0]==0x816cdeb8);
    puts("Texture selection tests passed");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "texture.exe"
    subprocess.run([os.getenv("CC","gcc"),"-x","c","-","-o",exe],input=source.encode(),check=True)
    subprocess.run([exe],check=True)
