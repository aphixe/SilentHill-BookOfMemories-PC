"""Check optimized texture paths against the original conversions (from project root)."""
import os
from pathlib import Path
import subprocess
import tempfile

gfx = Path('runtime/gfx')
gpu = (gfx/'gfx_gpu.c').read_text(encoding='utf8')
soft = (gfx/'gfx_soft.c').read_text(encoding='utf8')


def function(text, declaration):
    start = text.index(declaration)
    return text[start:text.index('\n}', start)+2]


start = soft.index('else if (base == 0x0c000000u && !sw')
stop = soft.index('else if (base == 0x0c000000u)', start)
source = r"""
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>
typedef struct { uint32_t width, height, format, data, u_mode; } GfxTexture;
static uint8_t mem[1920*544*4+4], out[1920*544*4+1];
#define G(a) (mem + (a))
""" + '\n'.join([
    function(gpu, 'static float h2f(uint16_t h) {'),
    function(gpu, 'static void store_half_target('),
    function(soft, 'static uint16_t float_to_half_soft(float f) {'),
    next(line for line in soft.splitlines() if line.startswith('static const uint8_t u4_order[')),
    next(line for line in soft.splitlines() if line.startswith('static int tex_stride(')),
]) + """
static int try_copy(GfxTexture *t) {
    uint32_t base = t->format & 0xff000000u, sw = (t->format >> 12) & 7;
    uint32_t w = t->width, h = t->height;
    int fast = 0;
    if (0) {}
""" + soft[start:stop] + """
    return fast;
}
int main(void) {
    uint8_t in[9], dst[10];
    for (unsigned order=0; order<4; ++order)
        for (unsigned i=0; i<65536; ++i) {
            uint16_t c[4] = {i, i+1, i+2, i+3}, expected[4];
            for (unsigned k=0; k<4; k++)
                expected[u4_order[order][k]] = float_to_half_soft(h2f(c[k]));
            memcpy(in+1, c, 8);
            memset(dst, 0xa5, sizeof dst);
            store_half_target(dst+1, in+1, 1, order);
            assert(!memcmp(dst+1, expected, 8));
            assert(dst[0]==0xa5 && dst[9]==0xa5);
        }
    for (unsigned i=0; i<sizeof mem; ++i) mem[i]=(uint8_t)(i*37);
    GfxTexture t = {1920,544,0x0c000000,0,0};
    for (unsigned i=0; i<=4; i+=4) {
        t.data=i;
        out[sizeof out-1]=0xa5;
        assert(try_copy(&t));
        assert(!memcmp(out, mem+i, sizeof out-1));
        assert(out[sizeof out-1]==0xa5);
    }
    t.data=0xfffffffc; assert(!try_copy(&t));
    t.data=0; t.width=1919; assert(!try_copy(&t));
    t.width=1920; t.format=0x0c001000; assert(!try_copy(&t));
    t.format=0x0c000000; t.u_mode=16; assert(!try_copy(&t));
    puts("Half target round trips and linear RGBA views passed.");
}
"""

compiler = os.getenv('CC', 'toolchain/llvm-mingw/bin/clang.exe' if os.name == 'nt' else 'cc')
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder)/'test_linear.exe'
    subprocess.run([compiler, '-O2', '-x', 'c', '-', '-o', exe], input=source.encode(), check=True)
    subprocess.run([exe], check=True)
