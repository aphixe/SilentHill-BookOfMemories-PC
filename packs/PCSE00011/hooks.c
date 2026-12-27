/*
 * Silent Hill: Book of Memories (PCSE00011): its hooks, built into this game alone.
 *
 * The boot logos run on a thread of their own for a fixed time, drawing
 * through the one GXM context, while the main thread loads the title screen. On a Vita the load outlasts the logos. Here
 * it finishes in a moment, and the world's draws (main thread, job queue) land inside and between the logo thread's
 * scenes: sceGxmDraw -> NOT_WITHIN_SCENE, the game's fatal error. So: anyone else entering the renderer waits for the
 * logos to end, as they would have on the console. A thread holding the render lock never waits,
 * since the logo thread needs that lock.
 */
#include "hooks.h"
#include "book_vr.h"
#include <unistd.h>

/* #10, US 1.00. The Zone 18 stop landed halfway through a MOVT.
 * Check only the selected halfword after each bounds check in the
 * command loop. Offsets are relative to the TBH table, in halfwords.
 * Preserve every other destination, including unrelated failures. */
static void sh_check_dispatch(uint32_t base, uint32_t index, const uint16_t *offsets, unsigned count) {
	if (index >= count) return;
	uint32_t slot = base + 2 * index;
	uint16_t value = RD16(slot);
	if (value == offsets[index]) return;
	if ((base == 0x813aa8aeu || base == 0x813aad0cu) && base + 2u * value != 0x813c2e52u) return;
	WR16(slot, offsets[index]);
	fprintf(stderr, "    command table %#x[%u]: restored target %#x (was %#x)\n",
	        base, index, base + 2u * offsets[index], base + 2u * value);
}

static void sh_check_audio_command(uint32_t base, uint32_t index) {
	static const uint16_t offsets[] = {
		0x26, 0x6f0, 0x164, 0x14d, 0x1bf, 0x128, 0x115, 0x2d5,
		0x4a9, 0x1bf, 0x13c, 0x474, 0x102, 0x2c3, 0x467, 0x1bf,
		0x45f, 0x1c3, 0x446, 0x439, 0x419, 0x40d, 0x2b3, 0x1bf,
		0x397, 0x227, 0x2ef, 0x1d3, 0x455, 0x2f9, 0x5cc, 0x42c,
		0x29f, 0x425, 0x52f, 0x54, 0x1bf, 0x259
	};
	sh_check_dispatch(base, index, offsets, sizeof offsets / sizeof *offsets);
}

void recomp_ihook_sh_command_table(Cpu *c, int reg) {
	sh_check_audio_command(0x813aa8ae, c->r[0]);
}

void recomp_ihook_sh_audio_command_table(Cpu *c, int reg) {
	sh_check_audio_command(0x813c63a6, c->r[0]);
}

void recomp_ihook_sh_subcommand_table(Cpu *c, int reg) {
	static const uint16_t offsets[] = {0x7, 0x15f, 0x156, 0x12e, 0x148, 0x143, 0x151};
	sh_check_dispatch(0x813aad0c, c->r[3], offsets, sizeof offsets / sizeof *offsets);
}

/* #17, US 1.01. The effect initializer switches on its type in r1.
 * Restore its constant branch offset before the inline table is read. */
void recomp_ihook_sh_effect_type_table(Cpu *c, int reg) {
	static const uint16_t offsets[] = {0x8, 0x21, 0x21, 0xa, 0x13, 0x1d};
	sh_check_dispatch(0x8124eff4, c->r[1], offsets, sizeof offsets / sizeof *offsets);
}

/* Zone 18, US 1.00. A child in the recursive bounds calculation can
 * lack the transform getter used by both 81435962 and 814363c6.
 * Use the inactive-child path, which returns four zero floats. Only
 * change the loaded flag, leaving the object's active byte intact. */
void recomp_ihook_sh_bounds_active(Cpu *c, int reg) {
	if (!c->r[1] || !c->r[5]) return;
	uint32_t table = RD32(c->r[5]);
	if (table && RD32(table + 0xd4)) return;
	c->r[1] = 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped bounds for child without transform getter\n");
}

/* US 1.00, after loading body->callback and before the null test.
 * Zone 18 supplied 0x812d4243 as a body, reading 0x5eed880b from
 * instruction bytes. A body has word-aligned float fields. Skip its
 * optional callback and output stores via 81368cfc, keeping body indices
 * intact. Thumb callbacks themselves may legitimately be odd. */
void recomp_ihook_sh_body_callback(Cpu *c, int reg) {
	uint32_t body = c->r[6];
	if (body && !(body & 3)) return;
	if (c->r[1]) {
		static unsigned logged;
		if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
			fprintf(stderr, "    sh: skipped physics callback %#x for invalid body %#x\n",
			        c->r[1], body);
		c->r[1] = 0;
	}
}

/* Resolve the selected executable's globals once, before guest threads start.
 * The loading flags are adjacent on both supported versions. */
static struct {
    uint32_t logo_active, render_depth, render_owner, loading_texture, loading_stop;
    uint32_t gfx_context, vertex_slot, fragment_slot;
    uint32_t music_fn, music_name, audio_manager;
} sh;
static void sh_music_poll(Cpu *c);

static struct {
	uint32_t player, health, hands, condition, karma, hud, display;
	uint32_t attributes, targets;
	float stats[6];
	int ammo, durability, lock, custom;
	float target;
} cheats;

/* The health setter receives the new HP in s0 before it applies the maximum.
 * Leave damage handling and hit reactions enabled. Never revive a dead actor. */
void recomp_ihook_sh_health(Cpu *c, int reg) {
	if (!cheats.health || !cheats.player || !c->r[0] || c->r[0] != RD32(cheats.player)) return;
	uint32_t bits = RD32(c->r[0] + cheats.health);
	float hp;
	memcpy(&hp, &bits, sizeof hp);
	if (hp > 0 && c->vfp.f[0] < 1.0f && c->vfp.f[0] < hp) {
		static int logged;
		if (!logged++) fprintf(stderr, "    Infinite health: limited damage to 1 HP\n");
		c->vfp.f[0] = 1.0f;
	}
}

/* US 1.00 physics pass. The game copied the entries into scratch space
 * at 81368c1c. Its loop calls entry->descriptor->callback (81368d3c)
 * and then reads the descriptor again. Drop incomplete entries before
 * either access. The game appends its separate contact list afterwards. */
void recomp_ihook_sh_solver_entries(Cpu *c, int reg) {
	uint32_t pass = c->r[8], count = c->r[1];
	if (!pass || (int32_t)count <= 0) return;
	uint32_t list = RD32(pass + 0x10), end = RD32(pass + 0x18);
	if (!list || end < list || count > (end - list) / 4) return;

	uint32_t kept = 0;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t entry = RD32(list + 4 * i);
		uint32_t desc = entry ? RD32(entry + 0x14) : 0;
		if (!desc || !RD32(desc + 8)) continue;
		if (kept != i) WR32(list + 4 * kept, entry);
		++kept;
	}
	if (kept != count) {
		static unsigned logged;
		if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
			fprintf(stderr, "    sh: skipped incomplete physics entry before 81368d3c\n");
		WR32(pass + 4, kept);
		c->r[1] = kept;  /* next instruction tests this count for zero */
	}
}

/* After the weapon's wear calculation, before it checks for breakage.
 * Keep the previous condition for either equipped hand. Ammo and repairs
 * use separate paths. Do not change weapons held by other actors. */
void recomp_ihook_sh_wear(Cpu *c, int reg) {
	if (!cheats.durability) return;
	uint32_t p = RD32(cheats.player), w = c->r[4];
	if (!p || !w || (RD32(p + cheats.hands) != w && RD32(p + cheats.hands + 4) != w)) return;
	uint32_t bits = RD32(w + cheats.condition);
	float before;
	memcpy(&before, &bits, sizeof before);
	if (c->vfp.f[0] < before) {
		static int logged;
		if (!logged++) fprintf(stderr, "    Infinite durability: blocked wear at %.2f\n", before);
		c->vfp.f[0] = before;
	}
}

static void sh_lock_karma(Cpu *c) {
	extern GuestFn guest_lookup(uint32_t);
	static uint32_t owner;
	uint32_t p = RD32(cheats.player);
	if (!p || !RD32(p + cheats.hands)) { owner = 0; return; }
	uint32_t bits = RD32(p + cheats.karma);
	float value;
	memcpy(&value, &bits, sizeof value);
	if (!(value >= 0 && value <= 100)) return;
	if (owner != p) {
		owner = p;
		if (!cheats.custom) cheats.target = value;
		fprintf(stderr, "    Karma lock: holding %.2f\n", cheats.target);
	}
	if (value == cheats.target) return;
	memcpy(&bits, &cheats.target, sizeof bits);
	WR32(p + cheats.karma, bits);
	/* Refresh the local HUD using the same normalized value as the game. */
	uint32_t hud = RD32(cheats.hud);
	GuestFn fn = guest_lookup(cheats.display);
	if (hud && fn) {
		Cpu saved = *c;
		c->r[0] = hud;
		c->vfp.f[0] = cheats.target * 0.01f;
		fn(c);
		saved.stop = c->stop;
		*c = saved;
	}
}
/* registerZones takes the list size and the initial cursor separately.
 * r4 is a copy of the current zone after the original has been saved on
 * the stack for the slot metadata. Never change the player's save marker. */
void recomp_ihook_sh_zones(Cpu *c, int reg) {
	const char *slot = getenv("SH_SLOT");
	const char *dest = getenv("SH_TELEPORT_ZONE");
	int zone = 0;
	if (dest && (!slot || !strcmp(slot, "0"))) {
		while (*dest >= '0' && *dest <= '9' && zone <= 100)
			zone = zone * 10 + (*dest++ - '0');
		if (*dest || zone > 100) zone = 0;
	}
	if (reg == 4 && zone) c->r[4] = zone - 1;
	if (reg == 5 && c->r[5] < 99) {
		const char *opt = getenv("SH_UNLOCK_ZONES");
		if (zone || (opt && !strcmp(opt, "1"))) c->r[5] = 99;
	}
}

/* Immediately after the firing path subtracts a round, s1 is the
 * pending count. Preserve the magazine for the local player's hands only. */
void recomp_ihook_sh_ammo(Cpu *c, int reg) {
	if (!cheats.ammo) return;
	uint32_t p = RD32(cheats.player), w = c->r[4];
	if (!p || !w || (RD32(p + cheats.hands) != w && RD32(p + cheats.hands + 4) != w)) return;
	uint32_t bits = RD32(w + cheats.condition + 4);
	float before;
	memcpy(&before, &bits, sizeof before);
	if (before > 0 && c->vfp.f[1] < before) c->vfp.f[1] = before;
}

/* Base attributes precede the character level. Wait for a populated
 * character record and leave unselected values to normal progression. */
static void sh_apply_attributes(void) {
	uint32_t p = RD32(cheats.player);
	if (!p) return;
	uint32_t base = p + cheats.attributes;
	uint32_t level = RD32(base + 24);
	if (!level || level > 100) return;
	for (int i = 0; i < 6; ++i) {
		uint32_t bits = RD32(base + 4*i);
		float value;
		memcpy(&value, &bits, sizeof value);
		if (!(value >= 1 && value <= 25)) return;
	}
	for (int i = 0; i < 6; ++i) {
		if (!cheats.stats[i]) continue;
		uint32_t bits;
		memcpy(&bits, &cheats.stats[i], sizeof bits);
		/* The game copies these targets into the player during its update. */
		uint32_t target = cheats.targets + 4*i;
		if (RD32(target) != bits) WR32(target, bits);
	}
}

/* CGameView update, after the room camera has finished and before
 * restoring s16 (frame time) and r8 (view). Only follow the local player
 * in the normal overhead view. Leave scripted shots and other actors alone. */
void recomp_ihook_sh_view(Cpu *c, int reg) {
	extern int window_book_camera(float *, float *, float *, float *, int *);
	static uint32_t owner;
	static float heading, pitch;
	uint32_t view = c->r[8], player = cheats.player ? RD32(cheats.player) : 0;
	if (!view || !player || RD32(view + 0x98c) != player) { owner = 0; return; }
	float normal[3];
	memcpy(normal, G(view + 0x1c), sizeof normal);
	if (!(normal[0] > 0.90f && normal[0] < 1.01f && fabsf(normal[1] - 0.785398f) < 0.05f)) return;
	float look[5];
	if (book_vr_look(look)) {
		float pos[3];
		memcpy(pos, G(view + 4), sizeof pos);
		const float s = sinf(normal[1]), co = cosf(normal[1]);
		pos[0] += look[2] * co + look[4] * s;
		pos[1] += look[3];
		pos[2] += look[4] * co - look[2] * s;
		normal[0] = fminf(1.30f, fmaxf(0.48f, normal[0] - look[1]));
		normal[1] += look[0];
		memcpy(G(view + 4), pos, sizeof pos);
		memcpy(G(view + 0x94), pos, sizeof pos);
		memcpy(G(view + 0x1c), normal, sizeof normal);
		owner = 0;
		return;
	}
	float dx, dy, ax, ay;
	int reset;
	if (!window_book_camera(&dx, &dy, &ax, &ay, &reset)) { owner = 0; return; }
	if (owner != player || reset) {
		owner = player;
		memcpy(&heading, G(player + 0xa8), sizeof heading);
		if (!isfinite(heading)) heading = normal[1];
		pitch = 0.30f;
		dx = dy = 0;
	}
	float dt = c->vfp.f[16];
	if (!(dt >= 0 && dt <= 0.1f)) dt = 0;
	heading = remainderf(heading + ax * dt * 2.6f + dx * 0.003f, 6.2831853f);
	pitch = fminf(0.85f, fmaxf(0.12f, pitch + ay * dt * 1.55f + dy * 0.003f));
	float pos[3], distance = 9.0f, planar = cosf(pitch) * distance;
	memcpy(pos, G(player + 0x8c), sizeof pos);
	pos[0] -= sinf(heading) * planar;
	pos[1] += 2.6f + sinf(pitch) * distance;
	pos[2] -= cosf(heading) * planar;
	float rotation[] = { pitch, heading, 0 };
	memcpy(G(view + 4), pos, sizeof pos);
	memcpy(G(view + 0x94), pos, sizeof pos);
	memcpy(G(view + 0x1c), rotation, sizeof rotation);
}

#include "book_shop.h"
#include "spatial.h"
#include "combat.h"
#include "book_doors.h"
#include "cleanup.h"
extern void sh_room_poll(Cpu *c);
static void sh_player_poll(Cpu *c) {
	if (!c->stop) sh_room_poll(c);
	shop_poll(cheats.player);
	if (cheats.attributes && cheats.targets) sh_apply_attributes();
	if (cheats.lock) sh_lock_karma(c);
	if (!c->stop) sh_music_poll(c);
}
#ifdef RECOMP_GAME_ADDRS
__attribute__((constructor)) static void sh_init_addresses(void) {
	extern void (*hook_pad_poll)(Cpu *);

	sh.music_fn = game_addr("music_fn");
	sh.music_name = game_addr("music_name");
	sh.audio_manager = game_addr("audio_manager");
	const char *god = getenv("SH_GOD_MODE");
	if (god && !strcmp(god, "1")) cheats.health = game_addr("health");
	const char *wear = getenv("SH_INFINITE_DURABILITY");
	const char *karma = getenv("SH_LOCK_KARMA");
	cheats.player = game_addr("local_player");
	keyless_init(cheats.player);
	shop_init();
	const char *ammo = getenv("SH_UNLIMITED_AMMO");
	static const char *keys[] = {"SH_STRENGTH", "SH_DEXTERITY", "SH_VITALITY",
	                             "SH_AGILITY", "SH_MIND", "SH_INTELLIGENCE"};
	for (int i = 0; cheats.player && i < 6; ++i) {
		const char *s = getenv(keys[i]);
		if (!s || !*s) continue;
		char *end;
		long value = strtol(s, &end, 10);
		if (!*end && value >= 1 && value <= 25) {
			cheats.stats[i] = (float)value;
			cheats.attributes = game_addr("attributes");
			cheats.targets = game_addr("attribute_targets");
		}
	}
	cheats.hands = game_addr("hands");
	cheats.condition = game_addr("condition");
	cheats.karma = game_addr("karma");
	cheats.hud = game_addr("hud");
	cheats.display = game_addr("karma_display");
	cheats.ammo = ammo && !strcmp(ammo, "1") && cheats.player && cheats.hands && cheats.condition;
	cheats.durability = wear && !strcmp(wear, "1") && cheats.player && cheats.hands && cheats.condition;
	if (karma && *karma && cheats.player && cheats.hands && cheats.karma && cheats.hud && cheats.display) {
		if (!strcmp(karma, "current")) cheats.lock = 1;
		else {
			char *end;
			long v = strtol(karma, &end, 10);
			if (end != karma && !*end && v >= 0 && v <= 100) {
				cheats.lock = cheats.custom = 1;
				cheats.target = (float)v;
			}
		}
	}
	hook_pad_poll = sh_player_poll;
	sh.logo_active = game_addr("logo_active");
	sh.render_depth = game_addr("render_depth");
	sh.render_owner = game_addr("render_owner");
	sh.loading_texture = game_addr("loading_texture");
	sh.loading_stop = game_addr("loading_stop");
	sh.gfx_context = game_addr("gfx_context");
	sh.vertex_slot = game_addr("vertex_slot");
	sh.fragment_slot = game_addr("fragment_slot");
}
#endif

extern uint32_t recomp_cur_tid(void);
static volatile uint32_t sh_logo_tid;

void recomp_hook_sh_logo_thread(Cpu *c) { sh_logo_tid = recomp_cur_tid(); }

void recomp_hook_sh_render_gate(Cpu *c) {
	uint32_t me = recomp_cur_tid();
	if (me == sh_logo_tid) return;
	while (RD8(sh.logo_active) && me != sh_logo_tid && !(RD32(sh.render_depth) > 0 && RD32(sh.render_owner) == me)) usleep(1000);
}

void recomp_hook_sh_t_stop(Cpu *c);
/*
 * The logo thread's last act (fn_81196faa, past its cleanup) is to start the loading screen, when the game is still
 * loading. fn_8119714e ends the loading screen and frees its textures: called in that window, it saw no loading screen yet
 * and freed them, and the loading thread then drew an uncached texture (a fatal error). On a Vita the load always outlasted
 * this. So ending the loading screen waits for the logo thread to have finished.
 */
static volatile int sh_logo_done;
void recomp_ihook_sh_logo_done(Cpu *c, int reg) { sh_logo_done = 1; }
void recomp_hook_sh_loading_end(Cpu *c) { while ((sh_logo_tid || RD8(sh.logo_active)) && !sh_logo_done) usleep(1000); }

/* tracing the loading screen's texture (a porting aid: SH_TRACE=1) */
#include <stdio.h>
#include <stdlib.h>
static void sh_trace(const char *what, Cpu *c) {
	static int on = -1; if (on < 0) on = getenv("SH_TRACE") != 0;
	if (on) fprintf(stderr, "sh: %-12s t%x r0 %x lr %x | loading %d logo %d done %d stop %d tex+4 %d\n", what, recomp_cur_tid(), c->r[0], c->r[14], RD8(sh.logo_active - 4), RD8(sh.logo_active), RD8(sh.logo_active + 8), RD8(sh.loading_stop), (int)RD32(sh.loading_texture + 4));
}
/* US 1.01, Zone 7. The trail interpolator uses a 128-byte scratch
 * array for (steps - 1) floats, followed by its saved indices. The
 * first update appends an extra group of points. Drop invalid updates
 * before either the point writer or the mesh builder sees them. */
int recomp_hook_guard_sh_trail(Cpu *c) {
	const uint32_t o = c->r[0];
	if (!o || (o & 3u)) return 1;
	const uint32_t steps = RD32(o + 12), cap = RD32(o + 44);
	const uint32_t cursor = RD32(o + 40);
	if (steps && steps <= 33 && steps < cap && cursor < cap &&
		RD32(o + 96) && RD32(o + 16) && RD32(o + 20)) {
		if (!RD8(o + 32)) return 0;
		if (RD32(o + 92)) {
			/* After wrap the interpolator still tries to use three prior
			 * groups. Restart as at creation before those indices go negative.
			 * A normal final point may advance past capacity and wrap. */
			if (!cursor && RD32(o + 108) >= 3) {
				WR32(o + 104, 1);
				WR32(o + 108, 0);
				WR32(o + 112, 0);
				static unsigned resets;
				unsigned n = __atomic_add_fetch(&resets, 1, __ATOMIC_RELAXED);
				if (n <= 5 || !(n & (n-1)))
					fprintf(stderr,"Z7 trail restart #%u obj=%#x steps=%u capacity=%u\n",n,o,steps,cap);
			}
			const uint32_t first = RD32(o + 104) != 0;
			if ((!first || steps < cap - cursor) &&
				(RD32(o + 108) < 3u - first || cursor + first * steps >= 3u * steps))
				return 0;
		}
	}
	static unsigned hits;
	unsigned n = __atomic_add_fetch(&hits, 1, __ATOMIC_RELAXED);
	if (n <= 5 || !(n & (n-1)))
		fprintf(stderr,"Z7 trail skipped #%u obj=%#x steps=%u cursor=%u capacity=%u lr=%#x\n",
				n,o,steps,cursor,cap,c->r[14]);
	return 1;
}

/* The view list sits between the count and the next global. A view
 * owns word-aligned fields. Validate the pass before setting viewports. */
int recomp_hook_guard_sh_views(Cpu *c) {
	const uint32_t count = RD32(0x81c11ca0u);
	if (!count) return 0;
	uint32_t view = RD32(0x81c11ca4u);
	if (count <= 2 && c->r[0] && !(c->r[0] & 3u) && view && !(view & 3u)) {
		if (count == 1) return 0;
		view = RD32(0x81c11ca8u);
		if (view && !(view & 3u)) return 0;
	}
	static unsigned hits;
	unsigned n = __atomic_add_fetch(&hits, 1, __ATOMIC_RELAXED);
	if (n <= 5 || !(n & (n-1)))
		fprintf(stderr,"Z7 view pass skipped #%u owner=%#x count=%u view=%#x lr=%#x\n",
				n,c->r[0],count,view,c->r[14]);
	return 1;
}

/* US 1.01 #17. A door transition can submit an unnamed texture with
 * no cache slot. Borrow the engine's built-in texture for this selection
 * only. Never assign a slot to the original or change cache ownership. */
void recomp_hook_sh_texture_select(Cpu *c) {
	const uint32_t object = c->r[0], fallback = 0x816cdeb8u;
	if (!object || object == fallback) return;
	const uint32_t slot = RD32(object + 4), count = RD32(0x81da230cu);
	if (slot && slot < count) return;
	if (RD8(object + 8) != 0 || !count) return;
	const uint32_t index = RD32(fallback + 4);
	const uint32_t table = RD32(0x816cdeb4u);
	if (!table || !index || index >= count) return;
	const uint32_t entry = table + index * 0x94u;
	if (RD32(entry + 0x84) == 1 && !RD32(entry + 0x78)) return;
	static unsigned hits;
	unsigned n = __atomic_add_fetch(&hits, 1, __ATOMIC_RELAXED);
	if (n <= 10 || !(n & (n - 1)))
		fprintf(stderr, "Z7 texture fallback #%u object=%#x slot=%#x count=%u builtin=%u unit=%u lr=%#x\n",
				n, object, slot, count, index, c->r[1], c->r[14]);
	c->r[0] = fallback;
}

void recomp_hook_sh_t_cache(Cpu *c) { if (c->r[0] == sh.loading_texture) sh_trace("cache", c); }
void recomp_hook_sh_t_uncache(Cpu *c) { if (c->r[0] == sh.loading_texture) sh_trace("uncache", c); }
void recomp_hook_sh_t_prep(Cpu *c) { sh_trace("prep(c2c)", c); }
/* The start routine also ends the loading screen: with the logos still up it saw none, freed its texture and left it marked ready */
void recomp_hook_sh_t_start(Cpu *c) { sh_trace("start(1ba)", c); recomp_hook_sh_loading_end(c); }
void recomp_hook_sh_t_stop(Cpu *c) { sh_trace("stop(14e)", c); }
void recomp_hook_sh_t_thread(Cpu *c) { sh_trace("thread(550)", c); }

/* #17, US 1.01, psp2rend.cpp:673. Only the fragment variant allocation
 * at libgxm 8901720c is known to handle NULL (returns 805b0021).
 * After the size reload, r4 holds the allocation and [sp+12] the saved
 * caller. Take the existing zero-size exit on failure, returning NULL
 * in r4 via the normal epilogue. The cache and bind hooks below then
 * leave this variant retryable and suppress the incomplete draw. */
void recomp_ihook_sh_fragment_alloc(Cpu *c, int reg) {
	if (c->r[4] || !c->r[0] || RD32(c->r[13] + 12) != 0x89017210u) return;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: fragment variant allocation failed (%u bytes), returning NULL to GXM\n", c->r[0]);
	c->r[0] = 0;
}

/* #10: a failed fragment program creation left the output slot null.
 * The game appended the empty entry anyway, then drew with no fragment
 * program (psp2rend.cpp:4874). Keep the old cache length so a later
 * attempt can fill this slot. r10 holds the program being appended. */
void recomp_ihook_sh_fragment_cache(Cpu *c, int reg) {
	if (!c->r[10] && c->r[1]) --c->r[1];
}

/* This renderer serializes its draws on one GXM context. Only mark a
 * missing bind on this material path. A valid bind clears the marker,
 * including a cache hit. The other renderer paths are unaffected. */
static uint32_t sh_missing_fragment_ctx;
/* v1.01, material_gen3.cpp:792. During a room change the render worker
 * can receive an uncached material whose name getter is gone too. The
 * error reporter would call that empty slot. Return before storing it
 * in the current-material global. Keep the draw disabled on this worker
 * only until the next selection. Leave other cache failures visible. */
static _Thread_local int sh_unavailable_material;
int recomp_hook_guard_sh_material(Cpu *c) {
	uint32_t material = c->r[0];
	sh_unavailable_material = 0;
	if (!material || RD32(material + 4)) return 0;
	uint32_t table = RD32(material);
	if (table && RD32(table + 0x10)) return 0;
	sh_unavailable_material = 1;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped uncached material without a name getter\n");
	return 1;
}
/* v1.01, psp2rend.cpp:4823. The packet list renderer has no output
 * value. A missing type cannot supply either a program or the vertex
 * layout. Drop this list only, before touching the renderer state. */
int recomp_hook_guard_sh_packet(Cpu *c) {
	recomp_hook_sh_render_gate(c);
	uint32_t packet = c->r[0] ? RD32(c->r[0]) : 0;
	if (packet && RD32(packet + 8)) return 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped render packet without a type (psp2rend.cpp:4823)\n");
	return 1;
}
void recomp_ihook_sh_fragment_bind(Cpu *c, int reg) {
	__atomic_store_n(&sh_missing_fragment_ctx, c->r[1] ? 0 : c->r[0], __ATOMIC_RELAXED);
}
static int sh_missing_fragment(void) {
	if (sh_unavailable_material) return 1;
	uint32_t cx = __atomic_load_n(&sh_missing_fragment_ctx, __ATOMIC_RELAXED);
	return cx && cx == RD32(sh.gfx_context) && !RD32(cx + 0x1a0); /* no precomputed fragment state */
}
/* Starting a new character can leave a final transition draw after
 * sceGxmEndScene. Both the uniform reservation and sceGxmDraw require
 * the active-scene byte at +0x3d8. Recheck the live context each time
 * so the next scene can draw immediately, even with the same material. */
enum sh_draw_state { SH_READY, SH_NO_SCENE, SH_NO_VERTEX, SH_NO_FRAGMENT, SH_NO_MATERIAL };
static enum sh_draw_state sh_draw_state(void) {
	uint32_t cx = RD32(sh.gfx_context);
	if (cx && !RD8(cx + 0x3d8)) return SH_NO_SCENE;
	/* A failed program switch can invalidate the live vertex binding
	 * independently of the material cache. These are the two programs
	 * checked by sceGxmDraw before drawing (0x805b0008). */
	if (cx && !RD32(cx + 0x224)) return SH_NO_VERTEX;
	if (cx && !RD32(cx + 0x44)) return SH_NO_FRAGMENT;
	if (sh_unavailable_material) return SH_NO_MATERIAL;
	return sh_missing_fragment() ? SH_NO_FRAGMENT : SH_READY;
}
/* Use the existing empty batch and disabled draw paths. Check the scene
 * only at the final draw, after the renderer has set up the batch. */
void recomp_ihook_sh_batch_count(Cpu *c, int reg) {
	if (sh_missing_fragment()) c->r[5] = 0;
}
void recomp_ihook_sh_draw_gate(Cpu *c, int reg) {
	if (sh_draw_state() != SH_READY) c->r[0] = 1;
}
void recomp_ihook_sh_draw_enabled(Cpu *c, int reg) {
	enum sh_draw_state state = sh_draw_state();
	if (state == SH_READY) return;
	static unsigned logged;
	unsigned bit = 1u << state;
	static const char *const reason[] = {"", "outside an active scene", "without a vertex program",
	                                     "without a fragment program", "without a cached material"};
	if (!(__atomic_fetch_or(&logged, bit, __ATOMIC_RELAXED) & bit))
		fprintf(stderr, "    sh: skipping draw %s (psp2rend.cpp:4874)\n", reason[state]);
	c->r[0] = 0;
}

/* #9: psp2rend.cpp:4656/4696. Both loops ignore the reservation result.
 * An unsuccessful reservation can leave the previous draw's pointer in
 * the output slot. Invalidate it and use the game's missing-parameter
 * branch when there is no destination for this stage's uniforms. */
static void sh_check_reserve(uint32_t slot, uint32_t result) {
	if (!result && RD32(slot)) return;
	WR32(slot, 0);
	static unsigned logged;
	unsigned bit = slot == sh.vertex_slot ? 1u : 2u;
	if (!(__atomic_fetch_or(&logged, bit, __ATOMIC_RELAXED) & bit))
		fprintf(stderr, "    sh: missing %s uniform buffer (reserve result %#x), skipping uploads for this draw\n",
		        slot == sh.vertex_slot ? "vertex" : "fragment", result);
}
void recomp_ihook_sh_vertex_reserve(Cpu *c, int reg) { sh_check_reserve(sh.vertex_slot, c->r[0]); }
void recomp_ihook_sh_fragment_reserve(Cpu *c, int reg) { sh_check_reserve(sh.fragment_slot, c->r[0]); }
void recomp_ihook_sh_vertex_param(Cpu *c, int reg) { if (!RD32(sh.vertex_slot)) c->r[9] = 0; }

/* US 1.00, psp2rend.cpp:4656. At 81273e1e r9 holds the parameter and
 * r10 points to the upload record. The game passes offset zero and the
 * component count at +0x10. Mirror sceGxmSetUniformDataF's 0x805b0003
 * checks before the game's normal missing-parameter branch at 81273eb2. */
void recomp_ihook_sh_vertex_param_base(Cpu *c, int reg) {
	recomp_ihook_sh_vertex_param(c, reg);
	uint32_t param = c->r[9];
	if (!param) return;
	uint32_t format = RD32(param + 4);
	uint32_t category = format & 15, type = (format >> 4) & 15;
	uint32_t capacity = RD32(param + 8) * ((format >> 8) & 15);
	uint32_t count = RD32(c->r[10] + 0x10);
	if (category == 1 && type <= 8 && count <= capacity) return;

	c->r[9] = 0;
	static unsigned logged;
	if (!__atomic_exchange_n(&logged, 1, __ATOMIC_RELAXED))
		fprintf(stderr, "    sh: skipped invalid vertex uniform (category %u, type %u, count %u, capacity %u)\n",
		        category, type, count, capacity);
}

void recomp_ihook_sh_fragment_param(Cpu *c, int reg) { if (!RD32(sh.fragment_slot)) c->r[10] = 0; }

/* The type comparison calls the object's virtual getter.
 * When the getter is missing, use the comparison's existing false path
 * for a missing type argument. Leave the existing null checks in place. */
void recomp_hook_sh_type_compare(Cpu *c) {
	uint32_t object = c->r[0];
	if (!object || !c->r[1]) return;
	uint32_t vtable = RD32(object);
	if (!vtable || !RD32(vtable)) c->r[1] = 0;
}

/* Use the game's own Master_Volume_Music parameter on the game thread.
 * The game restores its mix on screen changes, so refresh an active override
 * periodically. Never modify the player's saved in-game audio options. */
static void sh_music_poll(Cpu *c) {
	extern GuestFn guest_lookup(uint32_t);
	extern uint64_t display_frames(void);
	static uint64_t last;
	static float applied = 1.0f;
	uint64_t frame = display_frames();
	if (!sh.music_fn || frame == last) return;
	float gain = (float)settings_float("music_volume", 1.0);
	if (!(gain >= 0 && gain <= 1)) gain = 1;
	if (gain == applied && (gain == 1 || frame - last < 15)) return;

	uint32_t mgr = RD32(sh.audio_manager);
	if (!mgr || !RD8(mgr + 5)) return;
	GuestFn fn = guest_lookup(sh.music_fn);
	if (!fn) return;
	last = frame;
	applied = gain;
	Cpu saved = *c;
	c->r[0] = mgr;
	c->r[1] = sh.music_name;
	c->r[2] = 0;
	c->r[3] = UINT32_MAX;
	c->vfp.f[0] = gain;
	fn(c);
	saved.stop = c->stop;
	*c = saved;
}
