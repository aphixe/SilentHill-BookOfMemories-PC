#include "book_lock.h"
/* The game has already checked room, visibility, hostility and range.
 * At the first result load, r4 is the query, r5 the player, r1 the list
 * of { actor, score }. Override only the R3 acquisition caller before
 * the original type check and target setter. Other queries share this code. */
extern int window_book_r3_state(void);
extern void window_book_release_target(void);
extern int sysmem_read_record(uint32_t, void *, uint32_t);
void recomp_ihook_sh_nearest(Cpu *c, int reg) {
	int state = window_book_r3_state();
	if (!state || !cheats.player || reg != 0 || c->r[5] != RD32(cheats.player)) return;
	uint32_t link = game_addr("lock_lr"), flag = game_addr("targetable");
	if (!link || !flag || RD32(c->r[13] + 12) != link) return;
	/* A second query during a held lock means the original enemy was
	 * invalidated. Require a new click instead of silently changing foes. */
	if (state == BOOK_RELEASE_FOR_NEXT) return;
	if (state == BOOK_LOCKED) {
		c->r[0] = 0;
		window_book_release_target();
		return;
	}
	uint32_t count = RD32(c->r[4] + 12), list = c->r[1], player = c->r[5];
	if (!count || count > 1024 || !list || list > UINT32_MAX - count * 8) return;
	float pos[3], best = INFINITY;
	memcpy(pos, G(player + 0x8c), sizeof pos);
	/* Keep identities for comparison only. Look up every candidate anew.
	 * Visit each eligible enemy before wrapping, even if distances change. */
	static uint32_t visited[1024];
	static unsigned used;
	if (state != BOOK_NEXT) used = 0;
	uint32_t current = used ? visited[used - 1] : 0;
	uint32_t fallback = 0, still_valid = 0;
	float next_best = INFINITY;
	uint32_t choice = 0;
	for (uint32_t i = 0; i < count; ++i) {
		uint32_t foe = RD32(list + i * 8);
		uint8_t allowed;
		float q[3];
		if (!foe || foe == player || (foe & 3) || foe > UINT32_MAX - flag ||
			!sysmem_read_record(foe + flag, &allowed, 1) || !allowed ||
			!sysmem_read_record(foe + 0x8c, q, sizeof q))
			continue;
		float x = q[0] - pos[0], y = q[1] - pos[1], z = q[2] - pos[2];
		float d = x * x + y * y + z * z;
		if (foe == current && isfinite(d)) {
			still_valid = foe;
			continue;
		}
		if (d < next_best) {
			fallback = foe;
			next_best = d;
		}
		unsigned j = 0;
		while (j < used && visited[j] != foe)
			++j;
		if (j != used) continue;
		if (d < best) {
			best = d;
			choice = foe;
		}
	}
	if (!choice || used == 1024) {
		used = 0;
		choice = fallback ? fallback : still_valid;
	}
	if (choice) visited[used++] = choice;
	c->r[0] = choice;
}

/* US and EU, both revisions. The active lock slot is four words after
 * karma. The candidate list can still contain a foe after release.
 * Never retain a guest pointer across updates or change combat state. */
static int book_locked_enemy(uint32_t player, float target[3]) {
	if (!cheats.karma) return 0;
	uint32_t slot = player + cheats.karma + 16, enemy = RD32(slot);
	if (!enemy || enemy == player || (enemy & 3)) return 0;
	uint32_t actor[38];
	if (!sysmem_read_record(enemy, actor, sizeof actor) || RD32(slot) != enemy || actor[0] < 0x81000000u ||
		actor[0] >= 0x82000000u)
		return 0;
	memcpy(target, actor + 35, 3 * sizeof(float));
	float pos[3];
	memcpy(pos, G(player + 0x8c), sizeof pos);
	float dx = target[0] - pos[0], dz = target[2] - pos[2], d2 = dx * dx + dz * dz;
	return d2 > .01f && d2 < 10000.f && fabsf(target[1] - pos[1]) < 40.f;
}

static void book_orbit_angle(uint32_t player, const float *target, float camera) {
	extern void window_book_set_orbit(float);
	float pos[3];
	memcpy(pos, G(player + 0x8c), sizeof pos);
	window_book_set_orbit(atan2f(target[0] - pos[0], target[2] - pos[2]) - camera);
}

#include "../gfx/book_fog.h"
#include "book_vr.h"
/* Compose one fresh viewer sample with the base view. Do not feed head
 * motion back into the orbit, target follow smoothing or next frame. */
static int book_head_pose(float pos[3], float *yaw, float *pitch, int third) {
    float look[5];
    if (!book_vr_look(look)) return 0;
    const float s = sinf(*yaw), co = cosf(*yaw);
    pos[0] += look[2] * co + look[4] * s;
    pos[1] += look[3];
    pos[2] += look[4] * co - look[2] * s;
    *pitch = fminf(1.30f, fmaxf(third ? -.85f : .48f, *pitch - look[1]));
    *yaw += look[0];
    return 1;
}

/* CGameView update, after the room camera has finished and before
 * restoring s16 (frame time) and r8 (view). Only follow the local player
 * in the normal overhead view. Leave scripted shots and other actors alone. */
void recomp_ihook_sh_view(Cpu *c, int reg) {
	extern int window_book_camera(float *, float *, float *, float *, int *);
	static uint32_t owner;
	static float heading, pitch, manual;
	uint32_t view = c->r[8], player = cheats.player ? RD32(cheats.player) : 0;
	extern void window_book_set_fade(float, float, float);
	extern void window_book_target(const float *, const float *, float, float);
	extern void window_book_combat(uint32_t, int);
	if (!view || !player || RD32(view + 0x98c) != player) {
		window_book_set_fade(0, 0, 0);
		owner = 0;
		return;
	}
	float normal[3], target[3], camera[3];
	memcpy(normal, G(view + 0x1c), sizeof normal);
	memcpy(camera, G(view + 4), sizeof camera);
	int tracking = settings_int("book_track", 0);
	int targeting = settings_int("book_r3_lock", 0);
	int locked = (tracking || targeting) && book_locked_enemy(player, target);

	int regular = normal[0] > 0.90f && normal[0] < 1.01f && fabsf(normal[1] - 0.785398f) < 0.05f;
	/* Guardian arenas rotate and zoom the overhead view. Allow the extra
	 * range only during a confirmed combat lock, never during the intro. */
	int arena = normal[0] > .76f && normal[0] < 1.10f && fabsf(normal[2]) < .05f;
	if (targeting && arena) window_book_combat(player, locked);
	if (tracking && locked && arena) regular = 1;
	int fade = settings_int("book_fade", 0);
	float dx, dy, ax, ay;
	int reset;
	if (!regular || !window_book_camera(&dx, &dy, &ax, &ay, &reset)) {
		if (regular && book_head_pose(camera, &normal[1], &normal[0], 0)) {
            memcpy(G(view + 4), camera, sizeof camera);
            memcpy(G(view + 0x94), camera, sizeof camera);
            memcpy(G(view + 0x1c), normal, sizeof normal);
        }
        float cutoff = 0, height = 0;
		if (regular && fade) {
			float pos[3];
			memcpy(pos, G(player + 0x8c), sizeof pos);
			height = camera[1] - pos[1];
			float forward = (pos[0] - camera[0]) * sinf(normal[1]) + (pos[2] - camera[2]) * cosf(normal[1]);
			float depth = forward * cosf(normal[0]) + (camera[1] - pos[1] - 2.5f) * sinf(normal[0]);
			if (depth > 4 && depth < 60) cutoff = depth;
		}
		window_book_set_fade(cutoff, height, normal[0]);
		if (book_fog_tracks_scene()) {
			float pos[3];
			memcpy(pos, G(player + 0x8c), sizeof pos);
			window_book_set_fog_camera(camera, normal, pos);
		}
		if (arena && locked && targeting) book_orbit_angle(player, target, normal[1]);
		if (arena && locked) window_book_target(target, camera, normal[1], normal[0]);
		owner = 0;
		return;
	}
	if (owner != player || reset) {
		owner = player;
		manual = 0;
		memcpy(&heading, G(player + 0xa8), sizeof heading);
		if (!isfinite(heading)) heading = normal[1];
		pitch = 0.30f;
		dx = dy = 0;
	}
	float dt = c->vfp.f[16];
	if (!(dt >= 0 && dt <= 0.1f)) dt = 0;
	heading = remainderf(heading + ax * dt * 2.6f + dx * 0.003f, 6.2831853f);
	pitch = fminf(0.85f, fmaxf(0.12f, pitch + ay * dt * 1.55f + dy * 0.003f));
	int shoulder = settings_int("book_shoulder", 0);
	extern float window_book_distance(void);
	float pos[3], distance = window_book_distance(), planar = cosf(pitch) * distance;
	float feet[3];
	memcpy(pos, G(player + 0x8c), sizeof pos);
	memcpy(feet, pos, sizeof feet);
	/* Aim along the shortest arc. Let a deliberate pan take precedence,
	 * then ease back. Keep the vertical stick under the player's control. */
	manual = (dx != 0 || ax != 0 || reset) ? .55f : fmaxf(0, manual - dt);
	if (tracking && locked && manual == 0) {
		float x = target[0] - pos[0], z = target[2] - pos[2];
		float desired = atan2f(x, z);
		if (shoulder) desired -= asinf(fminf(.45f, 1.30f / sqrtf(x * x + z * z)));
		float error = remainderf(desired - heading, 6.2831853f);
		float step = error * (1.f - expf(-9.f * dt));
		heading += fminf(4.8f * dt, fmaxf(-4.8f * dt, step));
	}
	pos[0] -= sinf(heading) * planar;
	pos[1] += 2.6f + sinf(pitch) * distance;
	pos[2] -= cosf(heading) * planar;
	if (shoulder) {
		pos[0] += 1.30f * cosf(heading);
		pos[1] += 0.35f;
		pos[2] -= 1.30f * sinf(heading);
	}
	float rotation[] = {pitch, heading, 0};
    int tracked = book_head_pose(pos, &rotation[1], &rotation[0], 1);
    float depth = distance;
    if (tracked) {
        float forward = (feet[0]-pos[0])*sinf(rotation[1]) + (feet[2]-pos[2])*cosf(rotation[1]);
        depth = forward*cosf(rotation[0]) + (pos[1]-feet[1]-2.6f)*sinf(rotation[0]);
    }
    window_book_set_fade(fade ? depth - .1f : 0, pos[1]-feet[1], rotation[0]);
    if (locked && targeting) book_orbit_angle(player, target, rotation[1]);
    if (locked) window_book_target(target, pos, rotation[1], rotation[0]);
    if (book_fog_tracks_scene()) window_book_set_fog_camera(pos, rotation, feet);
    memcpy(G(view + 4), pos, sizeof pos);
	memcpy(G(view + 0x94), pos, sizeof pos);
	memcpy(G(view + 0x1c), rotation, sizeof rotation);
}
