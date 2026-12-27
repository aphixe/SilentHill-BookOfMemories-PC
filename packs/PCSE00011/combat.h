/* PCSE00011 1.01, issue 17. The moving item's active flag and owner are
 * consumed before the transform callback. A detached item may have no
 * owner. An unreadable nonzero owner cannot supply the position at 0x8c
 * and basis at 0xc4. Do not publish a transform for that stale update. */
int recomp_hook_guard_sh_item_update(Cpu *c) {
	uint32_t item = c->r[0];
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	if (sh_fits(&ranges, item, 0x712)) {
		if (!RD8(item + 0x711)) return 0;
		uint32_t owner = RD32(item + 0x6a4);
		if (!owner || sh_fits(&ranges, owner, 0xe8)) return 0;
	}
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped stale item update\n");
	return 1;
}

/* The audio worker (813e9512) immediately retries this tick until its
 * quit flag is set. Without the manager or its lock the tick cannot run.
 * Back off for one short interval so it can observe shutdown or recovery
 * without repeatedly calling the kernel with a missing mutex. */
int recomp_hook_guard_sh_audio_tick(Cpu *c) {
	if (c->r[0] && RD32(0x8232d4f8u)) return 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: audio manager or lock missing, waiting to retry\n");
	usleep(5000);
	return 1;
}

/* Issue 17, US 1.01. Audio voices use [first, end) with capacity
 * measured in pointers (813e9cbe..813e9d4a). Validate before computing
 * a reverse index. A torn start/end pair must not be walked as a list. */
void recomp_ihook_sh_voice_end(Cpu *c, int reg) {
	if (reg != 2 && reg != 7) return;
	uint32_t base = c->r[reg == 2 ? 1 : 6], end = c->r[reg];
	if (base == end) return;
	uint32_t capacity = RD32(0x8232d6f4u);
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	if (end > base && !(end & 3) && (end - base) / 4 <= capacity &&
	    sh_fits(&ranges, base, 4ull * capacity)) return;
	/* Let this pass take its normal empty path. Never invent a base
	 * from a stale end or allow cleanup to free unrelated entries. */
	c->r[reg] = base;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: ignored inconsistent voice list during cleanup\n");
}

/* 813ef3ec releases the optional voice at +4 and then rereads that
 * same field for destruction. An invalid nonzero field, e.g. 1 in the
 * frame 8712 report, must be absent for both reads. */
void recomp_ihook_sh_voice_child(Cpu *c, int reg) {
	if (reg != 5 || !c->r[5]) return;
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	if (sh_fits(&ranges, c->r[5], 12)) return;
	if (!sh_fits(&ranges, c->r[0], 0x14c)) return;
	WR32(c->r[0] + 4, 0);
	c->r[5] = 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: dropped stale child during voice cleanup\n");
}

/* US 1.01, Zone 7. This update clears a 512-byte cell table and a
 * 2000-byte visibility mask (stack +4 through +0x7d3). Its final loop
 * reads the same count again. Keep the previous frame's visibility if
 * the scene exceeds either table, before changing any of its state. */
int recomp_hook_guard_sh_visibility(Cpu *c) {
	enum { CELLS = 512, MASK = 2000, REFS = (0xd88 - 0xb88) / 4 };
	uint32_t world = c->r[0], cells = 0, items = 0;
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	const char *reason = "world";
	if (!sh_fits(&ranges, world, 0xe98)) goto skip;
	cells = RD32(world + 0x688);
	items = RD32(world + 0xe94);
	reason = "table size";
	if (cells > CELLS || items > MASK) goto skip;
	/* Each cell holds its own inline list ending at the next field
	 * (+0xd88). Entries are byte indices into the temporary mask. */
	for (uint32_t i = 0; i < cells; ++i) {
		uint32_t cell = RD32(world + 0x68c + 4 * i);
		reason = "cell";
		if (!sh_fits(&ranges, cell, 0xd9a)) goto skip;
		uint32_t count = RD32(cell + 0xb84);
		reason = "cell list";
		if (count > REFS) goto skip;
		for (uint32_t j = 0; j < count; ++j) {
			reason = "mask index";
			if (RD32(cell + 0xb88 + 4 * j) >= MASK) goto skip;
		}
	}
	return 0;
skip:
	{
		static unsigned logged;
		if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
			fprintf(stderr, "    sh: retained visibility (%s, %u cells, %u items)\n",
			        reason, cells, items);
	}
	return 1;
}

/* Issue 17, US 1.01. Optional comparison for the weapon trail effect.
 * 81092934 returns zero when all 20 slots are occupied. Callers store
 * that result in the left or right trail slot. Leave the actor, attack,
 * damage and equipped item alone. Off unless explicitly requested. */
int recomp_hook_guard_sh_weapon_trail(Cpu *c) {
	const char *off = getenv("SH_NO_WEAPON_TRAILS");
	if (!off || off[0] != '1' || off[1]) return 0;
	c->r[0] = 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: weapon trail disabled for comparison\n");
	return 1;
}

/* US 1.01 #17, leaving the Butcher room. The distance cleanup builds
 * a temporary removal list from the vector maintained by 810118a6.
 * Reject inconsistent lengths before the first iteration. Returning a
 * local count of zero preserves the function's ordinary empty epilogue. */
void recomp_ihook_sh_cleanup_count(Cpu *c, int reg) {
	if (reg != 0 || (int32_t)c->r[0] <= 0) return;
	uint32_t owner = c->r[10], count = c->r[0];
	struct sh_scene_ranges ranges;
	ranges.n = guest_mem_ranges(ranges.lo, ranges.hi, 65);
	if (sh_fits(&ranges, owner, 0x7768)) {
		uint32_t capacity = RD32(owner + 0x7750);
		uint32_t limit = RD32(owner + 0x7758);
		uint32_t data = RD32(owner + 0x7760);
		if (count <= capacity && count <= limit && limit <= INT32_MAX &&
		    sh_fits(&ranges, data, 4ull * capacity)) return;
	}
	c->r[0] = 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped inconsistent distance cleanup list (%u entries)\n", count);
}
