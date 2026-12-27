/* PCSE00011 1.01, Zone 7. The movement update unregisters an object
 * before finding its new cells. The insertion routine at 81300022
 * stores up to eight indices and uses a vector of 20-byte records.
 * Check the same bounds before removal decrements a count or shifts
 * the tail. A scene can contain both static and allocated objects. */
#include "hle.h"

struct sh_scene_ranges {
	uint32_t lo[65], hi[65];
	int n;
};

static int sh_fits(const struct sh_scene_ranges *ranges, uint32_t addr, uint64_t size) {
	if (!addr || (addr & 3)) return 0;
	for (int i = ranges->n - 1; i >= 0; --i) {
		if (addr >= ranges->lo[i] && addr < ranges->hi[i] &&
		    size <= ranges->hi[i] - addr) return 1;
	}
	return 0;
}

static const char *sh_check_cell(const struct sh_scene_ranges *ranges, uint32_t world,
                                 uint32_t cells, uint32_t index) {
	if (cells > INT32_MAX || index >= cells || !sh_fits(ranges, world, 0x690ull + 4ull * index))
		return "cell index";
	uint32_t cell = RD32(world + 0x68c + index * 4);
	if (!sh_fits(ranges, cell, 0x120)) return "cell";
	uint32_t count = RD32(cell + 0x118);
	if (!count) return NULL;
	uint32_t capacity = RD32(cell + 0x10c);
	if (count > capacity || capacity > UINT32_MAX / 20u) return "record count";
	if (!sh_fits(ranges, RD32(cell + 0x11c), 20ull * count)) return "record range";
	return NULL;
}

void recomp_ihook_sh_spatial_members(Cpu *c, int reg) {
	if (reg != 2 || !c->r[2]) return;
	/* The prologue already reused r0. Read the same world as 81300344. */
	uint32_t world = RD32(0x816d3e88u), object = c->r[1], count = c->r[2], kept = 0;
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	const char *reason = NULL;
	if (count > 8 || !sh_fits(&ranges, object, 0x130 + count * 4)) {
		reason = "membership count or object";
	} else if (!sh_fits(&ranges, world, 0x68c)) {
		reason = "world";
	} else {
		uint32_t cells = RD32(world + 0x688);
		for (uint32_t i = 0; i < count; ++i) {
			uint32_t index = RD32(object + 0x130 + i * 4);
			const char *bad = sh_check_cell(&ranges, world, cells, index);
			if (bad) { reason = bad; continue; }
			/* Only compact the outgoing indices, cleared at 813003be.
			 * The game's own loop still removes every valid entry. */
			if (kept != i) WR32(object + 0x130 + kept * 4, index);
			++kept;
		}
	}
	if (kept == count) return;
	c->r[2] = kept;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped stale spatial membership (%s, kept %u of %u)\n",
		        reason, kept, count);
}

/* US 1.01, issue 17. The visibility loop reads the active bit before
 * consulting cell membership and setting the visible flag. Every visible
 * object needs the method at +0xb8 (frame 10645). If the record or method
 * is gone, use the inactive branch for this pass. Do not change the scene
 * object, the owning list or the following entries. */
void recomp_ihook_sh_scene_active(Cpu *c, int reg) {
	if (reg != 0 || !(c->r[0] & 1)) return;
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	uint32_t object = c->r[10];
	if (sh_fits(&ranges, object, 0x154)) {
		uint32_t table = RD32(object);
		if (sh_fits(&ranges, table, 0xbc) && RD32(table + 0xb8)) return;
	}
	c->r[0] &= ~1u;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped incomplete scene object for this draw\n");
}

/* PCSE00011 1.01. The scene update at 812dede4 processes entries
 * flagged 8. A failed type query at 812dee42 can still lead straight
 * into an absent activation callback (812defe0, frame 12743). Do not
 * enqueue that entry for a second pass. The other path can deactivate
 * a previously active actor. Only require the applicable callback. */
void recomp_ihook_sh_actor_flags(Cpu *c, int reg) {
	if (reg != 6 || !(c->r[6] & 8)) return;
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	uint32_t object = c->r[5], flags = c->r[6];
	if (sh_fits(&ranges, object, 0x150)) {
		uint32_t table = RD32(object), method = flags & 0x10 ? 0x94 : 0x90;
		if (sh_fits(&ranges, table, method + 4) && RD32(table) && RD32(table + method) &&
		    ((flags & 0x20) || RD32(object + 0x12c) <= 8)) return;
	}
	c->r[6] = flags & ~8u;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped incomplete actor before scene update\n");
}
