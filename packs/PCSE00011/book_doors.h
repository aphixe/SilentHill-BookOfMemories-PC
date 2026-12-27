/* The normal padlock interaction still decides which door can be used.
 * Supply a key only to that comparison, then omit the optional payer in
 * the game's unlock routine. Never change the inventory or room state. */
static uint32_t keyless_player_slot;

static void keyless_init(uint32_t player_slot) {
	const char *enabled = getenv("SH_KEYLESS_DOORS");
	keyless_player_slot = 0;
	if (enabled && !strcmp(enabled, "1") && !getenv("SH_SLOT") &&
	    !getenv("BOM_ROOM") && !getenv("BOM_PEERS"))
		keyless_player_slot = player_slot;
	if (keyless_player_slot)
		fprintf(stderr, "    Keyless doors enabled for single-player\n");
}

static int keyless_local(uint32_t player) {
	return keyless_player_slot && player && player == RD32(keyless_player_slot);
}

void recomp_ihook_sh_door_key(Cpu *c, int reg) {
	if (reg == 0 && c->r[0] == 0 && keyless_local(c->r[4])) {
		c->r[0] = 1;
		fprintf(stderr, "    Keyless doors granted a key for this interaction\n");
	}
}

void recomp_ihook_sh_door_spend(Cpu *c, int reg) {
	/* 1.00 resolves the payer with a call (return in r0), 1.01 copies
	 * the payer into r4. Both explicitly allow a door with no payer. */
	int payer = reg == -1 ? 0 : 4;
	if ((reg == -1 || reg == 4) && keyless_local(c->r[payer])) {
		c->r[payer] = 0;
		fprintf(stderr, "    Keyless doors waived the unlock cost\n");
	}
}
