"""Check the two US 1.01 pre-call guards with the doors.24 crash values."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

pack = Path("packs/PCSE00011")
versions = tomllib.loads((pack / "pack.toml").read_text(encoding="utf8"))["versions"]
for version, config in versions.items():
    for hook in ("0x810924b0:guard_sh_trail", "0x811b10ca:guard_sh_views"):
        assert (hook in config["HOOKS"].split()) == (version == "1.01")
text = (pack / "hooks.c").read_text(encoding="utf8")
start = text.index("int recomp_hook_guard_sh_trail(")
end = text.index("\n}", text.index("int recomp_hook_guard_sh_views("))+2
source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct { uint32_t r[16]; } Cpu;
static uint32_t views[3]={1,0x1000,0x2000}, trail[32];
static uint32_t RD32(uint32_t a) {
    if(a>=0x81c11ca0 && a<=0x81c11ca8) return views[(a-0x81c11ca0)/4];
    assert(a>=0x3000 && a<0x3080);
    return trail[(a-0x3000)/4];
}
#define WR32(a,v) (trail[((a)-0x3000)/4]=(v))
#define RD8(a) (RD32(a)&255)
""" + text[start:end] + r"""
int main(void) {
    Cpu c={{0x3000}};
    assert(!recomp_hook_guard_sh_views(&c));
    views[0]=2; assert(!recomp_hook_guard_sh_views(&c));
    views[2]=0; assert(recomp_hook_guard_sh_views(&c));
    views[0]=1;
    views[1]=0x8092c6ca; assert(recomp_hook_guard_sh_views(&c));
    c.r[0]=0x8ba300ff; assert(recomp_hook_guard_sh_views(&c));
    views[1]=0x1000; assert(recomp_hook_guard_sh_views(&c));
    c.r[0]=0x3000;
    trail[3]=8; trail[11]=32;
    trail[4]=trail[5]=trail[23]=trail[24]=0x4000;
    trail[8]=trail[26]=1;
    assert(!recomp_hook_guard_sh_trail(&c));
    trail[10]=16; assert(!recomp_hook_guard_sh_trail(&c));
    trail[10]=24; assert(recomp_hook_guard_sh_trail(&c));
    trail[26]=0; assert(!recomp_hook_guard_sh_trail(&c));
    trail[10]=32; assert(recomp_hook_guard_sh_trail(&c));
    trail[10]=480; trail[11]=482; trail[27]=60;
    assert(!recomp_hook_guard_sh_trail(&c));
    trail[10]=0; trail[28]=472;
    assert(!recomp_hook_guard_sh_trail(&c));
    assert(trail[26]==1 && !trail[27] && !trail[28]);
    trail[10]=0; trail[11]=128;
    trail[3]=33; assert(!recomp_hook_guard_sh_trail(&c));
    trail[3]=34; assert(recomp_hook_guard_sh_trail(&c));
    trail[3]=0; assert(recomp_hook_guard_sh_trail(&c));
    trail[3]=8; trail[24]=0; assert(recomp_hook_guard_sh_trail(&c));
    puts("View and trail checks passed");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "views.exe"
    subprocess.run([os.getenv("CC","gcc"),"-x","c","-","-o",exe], input=source.encode(),check=True)
    subprocess.run([exe],check=True)
