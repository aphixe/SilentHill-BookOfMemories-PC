/* Local player data used by SET_MR, BUY_BACKPACK and BUY_ITEM.
 * Wait for an initialized player and inventory. The artifact register
 * holds a 24-byte record per type, separate from equipped slots. */
static struct {
	uint32_t wallet, backpack, attacks, artifacts;
	int money, instant, expansion;
	uint32_t granted_player, granted_list;
} shop_cheats;

#ifdef RECOMP_GAME_ADDRS
static int shop_enabled(const char *key) {
	const char *value = getenv(key);
	return value && !strcmp(value, "1");
}
static void shop_init(void) {
	shop_cheats.money = shop_enabled("SH_UNLIMITED_MONEY");
	shop_cheats.instant = shop_enabled("SH_INSTANT_REWARDS");
	shop_cheats.expansion = shop_enabled("SH_REWARD_EXPANSION");
	shop_cheats.wallet = game_addr("wallet");
	shop_cheats.backpack = game_addr("backpack");
	shop_cheats.attacks = game_addr("power_attacks");
	shop_cheats.artifacts = game_addr("artifacts");
}
#endif

static void shop_poll(uint32_t player_slot) {
	if (!player_slot || (!shop_cheats.money && !shop_cheats.instant)) return;
	uint32_t p = RD32(player_slot);
	if (!p) { shop_cheats.granted_player = 0; return; }
	if (!shop_cheats.wallet || !shop_cheats.backpack) return;
	uint32_t level = RD32(p + shop_cheats.wallet + 40);
	uint32_t bag = p + shop_cheats.backpack;
	if (level < 1 || level > 100 || RD32(bag) > 5 || RD32(bag+4) != RD32(bag)) return;
	if (shop_cheats.money && RD32(p + shop_cheats.wallet) < 999999)
		WR32(p + shop_cheats.wallet, 999999);
	if (!shop_cheats.instant || !shop_cheats.attacks || !shop_cheats.artifacts) return;
	/* Same capacities as BUY_BACKPACK(5). Never replace the bag contents. */
	if (RD32(bag) < 5) {
		WR32(bag, 5); WR32(bag+4, 5);
		WR32(bag+0x48, 9); WR32(bag+0x50, 9); WR32(bag+0x58, 4);
	}
	for (int i = 0; i < 7; ++i)
		if (!RD8(shop_cheats.attacks+i)) WR8(shop_cheats.attacks+i, 1);
	uint32_t count = RD32(shop_cheats.artifacts+12), list = RD32(shop_cheats.artifacts+16);
	if (!list || !count || count > 128 || list > UINT32_MAX - count*24) return;
	if (shop_cheats.granted_player == p && shop_cheats.granted_list == list) return;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t row = list + 24*i;
		if (RD32(row+4) && !shop_cheats.expansion) continue;
		if (!RD32(row+12)) WR32(row+12, 1);
		if (!RD8(row+8)) WR8(row+8, 1);
	}
	shop_cheats.granted_player = p;
	shop_cheats.granted_list = list;
}
