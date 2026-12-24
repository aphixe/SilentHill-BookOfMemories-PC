/* From the repository root:
 * gcc -Irecompiler -Iruntime/core -Iruntime/platform -Iruntime/gfx dev/sh-bom/test_uniform.c -o test_uniform
 */
#include "hooks.h"
#include <assert.h>
static uint32_t slots[2], context, precomputed;
static uint8_t scene_active = 1;
static uint32_t vertex = 1, fragment = 1;
static uint32_t object[5], methods[5], packet;
static uint8_t test_byte(uint32_t addr) {
	if (addr == 0) return 0; /* no boot logos in this test */
	assert(addr == context + 0x3d8);
	return scene_active;
}
static uint32_t *test_slot(uint32_t addr) {
	if (addr == 0x1000) return &packet;
	if (addr >= 0x2000 && addr < 0x2014) return &object[(addr - 0x2000) / 4];
	if (addr >= 0x3000 && addr < 0x3014) return &methods[(addr - 0x3000) / 4];
	if (addr == 0x816aff44u) return &context;
	if (addr == context + 0x1a0) return &precomputed;
	if (addr == context + 0x224) return &vertex;
	if (addr == context + 0x44) return &fragment;
	assert(addr == 0x81d898c4u || addr == 0x81d898c8u);
	return &slots[addr == 0x81d898c8u];
}
#undef RD32
#undef RD8
#define RD8(addr) test_byte(addr)
#undef WR32
#define RD32(addr) (*test_slot(addr))
#define WR32(addr, value) (*test_slot(addr) = (value))
#include "../../packs/PCSE00011/hooks.c"
uint32_t recomp_cur_tid(void) { return 1; }
/* Standalone renderer tests have no camera input. */
int window_book_camera(float *dx, float *dy, float *ax, float *ay, int *reset) { return 0; }
uint8_t *recomp_mem;

int main(void) {
	sh.gfx_context = 0x816aff44u;
	sh.vertex_slot = 0x81d898c4u;
	sh.fragment_slot = 0x81d898c8u;
	Cpu draw = {0};
	Cpu allocation = {0};
	allocation.r[13] = 0x2000;
	allocation.r[0] = 0xc7;
	object[3] = 0x89017210;
	allocation.r[4] = 0x12340000;
	recomp_ihook_sh_fragment_alloc(&allocation, 0);
	assert(allocation.r[0] == 0xc7 && allocation.r[4] == 0x12340000);
	allocation.r[4] = 0;
	object[3] += 4;
	recomp_ihook_sh_fragment_alloc(&allocation, 0);
	assert(allocation.r[0] == 0xc7);
	object[3] -= 4;
	recomp_ihook_sh_fragment_alloc(&allocation, 0);
	assert(!allocation.r[0] && !allocation.r[4]);
	object[3] = 0;
	puts("US 1.01 fragment allocation failure and caller isolation passed");
	context = 0x10514250;
	draw.r[0] = 0x1000;
	assert(recomp_hook_guard_sh_packet(&draw));
	packet = 0x2000;
	assert(recomp_hook_guard_sh_packet(&draw));
	object[2] = 0x4000;
	assert(!recomp_hook_guard_sh_packet(&draw));
	draw.r[0] = packet;
	object[0] = 0x3000;
	assert(recomp_hook_guard_sh_material(&draw));
	draw.r[5] = 12;
	recomp_ihook_sh_batch_count(&draw, 5);
	assert(!draw.r[5]);
	methods[4] = 0x5001;
	assert(!recomp_hook_guard_sh_material(&draw));
	methods[4] = 0;
	object[1] = 1;
	assert(!recomp_hook_guard_sh_material(&draw));
	draw.r[5] = 12;
	recomp_ihook_sh_batch_count(&draw, 5);
	assert(draw.r[5] == 12);
	puts("Missing packet type, material and recovery passed");
	draw.r[1] = 7;
	recomp_ihook_sh_fragment_cache(&draw, 1);
	assert(draw.r[1] == 6);
	draw.r[10] = 1234;
	recomp_ihook_sh_fragment_cache(&draw, 1);
	assert(draw.r[1] == 6);
	for (int pass = 0; pass < 4; pass++) {
		/* Missing material, precomputed state, other context, good rebind. */
		precomputed = pass == 1;
		draw.r[0] = context + (pass == 2 ? 64 : 0);
		draw.r[1] = pass == 3 ? 1234 : 0;
		recomp_ihook_sh_fragment_bind(&draw, 1);
		draw.r[5] = 42;
		recomp_ihook_sh_batch_count(&draw, 5);
		assert(draw.r[5] == (pass ? 42 : 0));
		draw.r[0] = 0;
		recomp_ihook_sh_draw_gate(&draw, 0);
		assert(draw.r[0] == (pass ? 0 : 1));
		draw.r[0] = 1;
		recomp_ihook_sh_draw_enabled(&draw, 0);
		assert(draw.r[0] == (pass ? 1 : 0));
	}
	puts("Fragment cache, draw gating and recovery passed");
	for (scene_active = 0; scene_active < 2; ++scene_active) {
		draw.r[0] = 0;
		recomp_ihook_sh_draw_gate(&draw, 0);
		assert(draw.r[0] == !scene_active);
		draw.r[0] = 1;
		recomp_ihook_sh_draw_enabled(&draw, 0);
		assert(draw.r[0] == scene_active);
	}
	puts("Transition draw and next scene recovery passed");
	scene_active = 1;
	for (int i = 0; i < 3; ++i) {
		vertex = i != 0;
		fragment = i != 1;
		draw.r[0] = 0;
		recomp_ihook_sh_draw_gate(&draw, 0);
		assert(draw.r[0] == (i < 2));
		draw.r[0] = 1;
		recomp_ihook_sh_draw_enabled(&draw, 0);
		assert(draw.r[0] == (i == 2));
	}
	puts("Live program bindings and recovery passed");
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
	/* Use object as the GXM parameter and methods as the upload record. */
	slots[0] = 456;
	object[2] = 3;
	draw.r[10] = 0x3000;
	for (unsigned category = 0; category < 3; ++category)
		for (unsigned type = 0; type < 16; ++type)
			for (unsigned count = 11; count <= 13; ++count) {
				object[1] = category | (type << 4) | (4 << 8);
				methods[4] = count;
				draw.r[9] = 0x2000;
				recomp_ihook_sh_vertex_param_base(&draw, 9);
				assert(draw.r[9] == (category == 1 && type <= 8 && count <= 12 ? 0x2000 : 0));
				assert(draw.r[10] == 0x3000 && slots[0] == 456);
			}
	object[1] = 0x401;
	methods[4] = 12;
	draw.r[9] = 0x2000;
	recomp_ihook_sh_vertex_param_base(&draw, 9);
	assert(draw.r[9] == 0x2000);
	slots[0] = 0;
	recomp_ihook_sh_vertex_param_base(&draw, 9);
	assert(!draw.r[9]);
	slots[0] = 456;
	recomp_ihook_sh_vertex_param_base(&draw, 9);
	assert(!draw.r[9]);
	puts("US 1.00 vertex parameter checks and recovery passed");

}
