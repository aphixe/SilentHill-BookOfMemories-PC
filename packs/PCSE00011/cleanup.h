/* US 1.01. Each cleanup call walks three lists without calling out.
 * Treat a repeated node in one list as its end. Keep state per thread. */
static _Thread_local struct {
	uint64_t seen[8192];
	uint32_t epoch[8192], generation;
} sh_walk;

void recomp_hook_sh_cleanup_begin(Cpu *c) {
	if (c->r[14] != 0x8122e161u) return;
	if (!++sh_walk.generation) {
		memset(sh_walk.epoch, 0, sizeof sh_walk.epoch);
		sh_walk.generation = 1;
	}
}

static int sh_seen(const Cpu *c, unsigned list, uint32_t node) {
	if (c->r[14] != 0x8122e161u || !sh_walk.generation) return 0;
	uint64_t key = ((uint64_t)list << 32) | node;
	unsigned i = ((node * 2654435761u) >> 19) ^ list;
	for (unsigned n = 0; n < 8192; ++n, i = (i + 1) & 8191) {
		if (sh_walk.epoch[i] != sh_walk.generation) {
			sh_walk.epoch[i] = sh_walk.generation;
			sh_walk.seen[i] = key;
			return 0;
		}
		if (sh_walk.seen[i] == key) {
			fprintf(stderr, "Z7 cleanup duplicate skipped list=%u node=%08x\n", list, node);
			return 1;
		}
	}
	return 0;
}

int recomp_ihook_branch_if_8139025e_sh_outer(const Cpu *c) { return sh_seen(c, 1, c->r[4]); }
int recomp_ihook_branch_if_81390254_sh_inner(const Cpu *c) { return sh_seen(c, 2, c->r[12]); }
int recomp_ihook_branch_if_8139029a_sh_tail(const Cpu *c)  { return sh_seen(c, 3, c->r[3]); }
