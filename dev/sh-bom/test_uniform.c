/* From the repository root:
 * gcc -Irecompiler -Iruntime/core -Iruntime/platform -Iruntime/gfx dev/sh-bom/test_uniform.c -o test_uniform
 */
#include "hooks.h"
#include <assert.h>
static uint32_t slots[2];
static uint32_t *test_slot(uint32_t addr) {
	assert(addr == 0x81d898c4u || addr == 0x81d898c8u);
	return &slots[addr == 0x81d898c8u];
}
#undef RD32
#undef WR32
#define RD32(addr) (*test_slot(addr))
#define WR32(addr, value) (*test_slot(addr) = (value))
#include "../../packs/PCSE00011/hooks.c"
uint32_t recomp_cur_tid(void) { return 1; }
uint8_t *recomp_mem;

int main(void) {
	for (int stage = 0; stage < 2; stage++) {
		void (*reserve)(Cpu *, int) = stage ? recomp_ihook_sh_fragment_reserve : recomp_ihook_sh_vertex_reserve;
		void (*param)(Cpu *, int) = stage ? recomp_ihook_sh_fragment_param : recomp_ihook_sh_vertex_param;
		Cpu c = {0};
		slots[1-stage] = 123;
		for (int draw = 0; draw < 3; draw++) {
			/* Failed reservation with stale output, null output, then recovery. */
			slots[stage] = draw == 1 ? 0 : 456;
			c.r[0] = draw == 0 ? 0x805b0004u : 0;
			reserve(&c, -1);
			c.r[9] = c.r[10] = 789;
			param(&c, 9+stage);
			assert(slots[stage] == (draw == 2 ? 456 : 0));
			assert(c.r[9+stage] == (draw == 2 ? 789 : 0));
			assert(slots[1-stage] == 123 && c.r[10-stage] == 789);
		}
	}
	puts("Both uniform stages passed");
}
