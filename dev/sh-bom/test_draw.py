"""Compile the draw checks and channel mapping from the renderer without a GPU.

Run with python dev/sh-bom/test_draw.py from the project root.
"""
import os
from pathlib import Path
import subprocess
import tempfile

gfx = Path("runtime/gfx")
gpu = (gfx / "gfx_gpu.c").read_text(encoding="utf-8")
sony = (gfx / "gxm_sony.c").read_text(encoding="utf-8")
view = gpu[gpu.index("static void view_swz_stored"):gpu.index("\n}", gpu.index("static int view_mode(")) + 2]
gxp = sony[sony.index("static int is_gxp("):].splitlines()[0]
# Simulated program wrappers expose the address in word zero. Stop where stream parsing begins.
start = sony.index("\td.vprog = RD32(vp);")
guard = sony[start:sony.index("\td.nattr =", start)]
source = r"""
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define GFX_TGT_GAMMA(fmt) (((fmt) >> 12) & 3u)
typedef struct { uint32_t format; } GfxTexture;
""" + view + r"""
static int passed;
#define RD32(x) (x)
#include <string.h>
static unsigned char programs[512];
#define G(p) (programs + (p))
static int mapped(uint32_t p, uint32_t bytes) {
    return p < sizeof programs && bytes <= sizeof programs - p;
}
""" + gxp + r"""
static void check(uint32_t vp, uint32_t fp) {
    struct { uint32_t vprog, fprog; } d;
""" + guard + r"""
    ++passed;
}
int main(void) {
    check(0x163a58e0, 0); /* #10 */
    check(0, 1);
    check(0, 0);
    assert(!passed);
    memcpy(programs + 4, "GXP", 3);
    memcpy(programs + 256, "GXP", 3);
    memcpy(programs + 508, "GXP", 3);
    check(0x37a1a35b, 256);
    check(0x40a00000, 256);
    check(4, 0x40a00000);
    check(32, 256);
    check(508, 256);
    assert(!passed);
    check(4, 256);
    assert(passed == 1);
    static const uint8_t pixel[6] = { 17, 53, 129, 217, 0, 255 };
    /* Guest memory bytes for the four orders written by the software renderer. */
    static const uint8_t packed[4][6] = {
        {17,53,129,217,0,255}, {129,53,17,217,0,255},
        {217,129,53,17,0,255}, {217,17,53,129,0,255}
    };
    static const uint8_t texture_swizzle[8][4] = {
        {0,1,2,3}, {2,1,0,3}, {3,2,1,0}, {1,2,3,0},
        {0,1,2,5}, {2,1,0,5}, {3,2,1,5}, {1,2,3,5}
    };
    for (uint32_t order=0; order<4; ++order) {
        for (uint32_t sw=0; sw<8; ++sw) {
            GfxTexture tex = {0x0c000000 | (sw<<12)};
            uint32_t bpp, map[4];
            assert(view_mode(order<<20,&tex,&bpp,map)==0 && bpp==4);
            for (int channel=0; channel<4; ++channel)
                assert(pixel[map[channel]] == packed[order][texture_swizzle[sw][channel]]);
            assert(view_mode((order<<20)|0x1000,&tex,&bpp,map)==(order ? -1 : 0));
        }
    }
    puts("32 color layout pairs match the CPU path; sRGB guard preserved");
}
"""

compiler = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "test_draw.exe"
    subprocess.run([compiler, "-x", "c", "-", "-o", exe], input=source.encode(), check=True)
    subprocess.run([exe], check=True)
