/* From the project root, compile with -O2 -ffunction-sections -Wl,--gc-sections
 * -Iruntime/gfx -Iruntime/core -Irecompiler. With no arguments this uses
 * synthetic instructions. Pass the PCSE00011 v1.00 game.img to also compare
 * the original and optimized blur on randomized inputs. */
#include <assert.h>
#include "usse.c"

uint8_t *recomp_mem;

static int samples;
static void sample_texture(void *ctx, int unit, float u, float v, float w, float lod, float out[4]) {
    assert(unit == 0);
    ++samples;
    out[0] = u; out[1] = v; out[2] = u*v; out[3] = 1;
}

static void compare_blur(const char *image) {
    const uint32_t addr = 0x10000;
    recomp_mem = calloc(1, 0x20000);
    FILE *file = fopen(image, "rb");
    /* Second VRIM segment, guest address 0x816b8738. Check the exact GXP
     * before using its offsets to decode the unmodified instructions. */
    assert(file && !fseek(file, 0x6b79e0, SEEK_SET));
    assert(fread(G(addr), 1, 1023, file) == 1023);
    fclose(file);
    uint32_t size;
    assert(RD32(addr + 8) == 1023 && usse_content_hash(addr, &size) == 0xd9d333aeu);
    UsseProgram *p = usse_decode_uncached(addr);
    assert(p && p->nsec == 8 && p->prim[1].op == OP_VBW);
    UsseProgram old = *p;
    old.nsec = 7;
    old.prim = decode_slice(addr + H_PRIM_OFF + RD32(addr + H_PRIM_OFF), 81, 0, &old.supported);
    for (int trial = 0; trial < 512; ++trial) {
        UsseDraw a = {0}, b;
        UsseInst ia = {0}, ib = {0};
        a.sa_unit[67] = 1;
        a.sa[66].u = 0x12000 - 4;
        for (int i = 0; i < 64; ++i) {
            a.sa[i].f = rand() / (float)RAND_MAX;
            float val = rand() / (float)RAND_MAX;
            memcpy(G(0x12000 + i*4), &val, 4);
        }
        b = a;
        usse_run_secondary(&old, &ia, &a);
        usse_run_secondary(p, &ib, &b);
        memset(&ia, 0, sizeof ia);
        ia.pa[0].f = rand() / (float)RAND_MAX;
        ia.pa[1].f = rand() / (float)RAND_MAX;
        ib = ia;
        usse_run_primary(&old, &ia, &a, NULL, sample_texture);
        usse_run_primary(p, &ib, &b, NULL, sample_texture);
        assert(!memcmp(&ia, &ib, sizeof ia));
    }
    assert(samples == 512 * 2 * 15);
    free(old.prim);
    usse_program_free(p);
    free(recomp_mem);
    puts("512 menu blur comparisons passed.");
}

int main(int argc, char **argv) {
    uint8_t image[256] = {0};
    recomp_mem = image;
    WR32(H_DEPSAMP_COUNT, 4);
    WR32(H_DEPSAMP_OFF, 160 - H_DEPSAMP_OFF);
    for (int k = 0; k < 4; ++k) {
        WR16(160 + 4*k, k);
        WR16(162 + 4*k, 3 + k);
    }
    UOp ops[4] = {0};
    UsseProgram p = {.is_fragment=1, .size=sizeof image, .nprim=4, .prim=ops, .prim_entry=-1};
    p.cont_base[19] = 64;
    UOp copy = {.op=OP_VBW, .sub=2, .sub2=1, .reps=4,
                .dst={.bank=BK_TEMP}, .s1={.bank=BK_SA, .num=67}, .s2={.bank=BK_IMM}};
    UOp sample = {.op=OP_SMP, .s1={.bank=BK_TEMP}};
    for (int trial = 0; trial < 13; ++trial) {
        ops[0] = (UOp){.op=OP_NOP};
        ops[1] = copy;
        ops[2] = sample;
        ops[3] = (UOp){.op=OP_NOP};
        switch (trial) {
        case 0: break;
        case 1: ops[2].op=OP_SMLSI; ops[3]=sample; break;
        case 2: ops[0].op=OP_SMLSI; break;
        case 3: ops[3].op=OP_BR; break;
        case 4: ops[1].pred_kind=1; break;
        case 5: ops[1].reps=3; break;
        case 6: ops[1].imm=1; break;
        case 7: ops[1].args[1]=1; break;
        case 8: ops[1].dst.num=2; break;
        case 9: ops[1].s1.num=68; break;
        case 10: p.size=175; break;
        case 11: p.size=sizeof image; WR16(172, 7); break;
        case 12: WR16(172, 3); ops[2].op=OP_NOP; ops[3]=sample; break;
        }
        forward_sampler_copies(&p, 0);
        UOperand src = ops[trial == 1 || trial == 12 ? 3 : 2].s1;
        if (trial <= 1 || trial == 12) assert(src.bank == BK_SA && src.num == 67);
        else assert(src.bank == BK_TEMP && src.num == 0);
    }
    puts("Sampler copies and fallback guards passed.");
    if (argc == 2) compare_blur(argv[1]);
}
