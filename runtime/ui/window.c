/*
 * The host window (SDL3): shows presented frames and turns keyboard and gamepad input into the
 * Vita's controller state. SDL wants the process's main thread, so in windowed mode the game runs
 * on its own thread (window_run) and hands each frame over through a shared buffer. Presentation
 * goes through SDL's GPU API (SDL_GPU): the software backend's frame is uploaded as a sampled
 * texture and blitted to the swapchain. This also stands up the SDL_GPUDevice/SDL_Window that a
 * future RECOMP_GFX=gpu backend (gfx_gpu.c) will render into directly instead of blitting.
 *
 * keys: arrows d-pad, Z cross, X circle, A square, S triangle, Enter start, Backspace select,
 *       Q/W L/R triggers; any SDL gamepad (A/B/X/Y as cross/circle/square/triangle); F1 cycles the
 *       performance overlay off / basic (FPS + frame time) / full (metrics.c); F10 (or a gamepad's
 *       Back+Start held together, or its Guide button) opens/closes the in-game menu (overlay.c*,
 *       Dear ImGui), Escape also closes it -- while it's open every key/mouse/gamepad event above
 *       goes to the menu instead, not the game (see the event loop's own comment on why). The mouse
 *       resting at the window's top edge slides the menu BAR down (overlay.cpp: the same settings,
 *       without pausing; every item shows its hotkey); mouse events always reach ImGui so it can see
 *       that hover, and one it captures (the bar, a menu, the pull tab) is never a touch. Escape
 *       hides the bar. The OS cursor hides after a few seconds still over the picture (overlay.cpp).
 * env:  RECOMP_HEADLESS=1   no window (tests, the checker); RECOMP_SCALE=n window scale (default 1)
 *       RECOMP_RENDER_SCALE=n the GPU backend's internal resolution (1-6, default 1; F2 cycles them: gfx_gpu.c)
 *       RECOMP_OSD=0|1|2    the overlay's level at start-up (default 0: see metrics.c and window_present_gpu's own comment on why the GPU path doesn't default it on)
 *       RECOMP_METRICS=1    one performance line to stderr a second (metrics.c), with or without a window
 *       RECOMP_OSD_DUMP=f   writes the overlay's own bitmap to f once, to check the font (see metrics.c)
 *       RECOMP_OVERLAY_DUMP=f.ppm  headless: renders the in-game menu once, open, over the next
 *                           presented frame, into an offscreen texture, and writes it to f -- so the
 *                           menu can be looked at without a screen (see overlay_dump_maybe below)
 *       RECOMP_OVERLAY_DUMP_UI=menu|menu:<tab>|bar|Game|View|Controls|Help|toast|intro[:pad|:touch][@<s>]|quit|layout[,...]  what that dump
 *                           shows (overlay.h: overlay_render_forced); several, comma-separated, write
 *                           one file each, f_<name>.ppm
 */
#include <SDL3/SDL.h>
#include "book_launch_display.h"
#include "book_lock.h"
#include "present_pacing.h"
#include "gpulock.h"   /* every SDL submit/fence call below is the locked one: Homebrew SDL 3.4.16's Metal fence race, see that header */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "rt.h"
#include "hle.h"
#include "gfx.h"
#include "metrics.h"
#include "settings.h"
#include "book_layout.h"
#include "overlay.h"
#include "padbind.h"
#include "book_backpack.h"
#include "framegen/framegen.h"

enum { SELECT = 0x1, START = 0x8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, LTRIG = 0x100, RTRIG = 0x200,
       TRIANGLE = 0x1000, CIRCLE = 0x2000, CROSS = 0x4000, SQUARE = 0x8000,
       /* a PS TV's pad only (window_input_pad2; the handheld's reads never see them): the stick clicks, and its L2/R2 here
        * (0x100/0x200 in its reads, where LTRIG/RTRIG become its L1/R1) */
       L3 = 0x2, R3 = 0x4, L1 = 0x400, R1 = 0x800, PAD_L2 = 0x10000, PAD_R2 = 0x20000 };

void (*window_f9)(void);   /* F9: set by a VERIFY build (verify.c's count window); none otherwise */
void (*window_f6)(void);   /* F6: set by a VERIFY build (verify.c's 60/30 A/B capture); none otherwise */
static uint64_t now_us(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000; }   /* metrics.c: the window loop's own upload/blit cost */

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uint8_t *frame;                 /* RGBA, the latest presented frame */
static uint32_t fw, fh, new_frame;
static volatile uint32_t buttons;
static volatile uint8_t sticks[4] = {128, 128, 128, 128};
/* a pad's sticks as it reports them, and through the deadzone ("stick_deadzone", 0-0.5: Settings, Controls; issue #8) into
 * sticks[]: radial, and rescaled so the zone's edge is the stick at rest and full tilt stays full tilt -- a worn pad's drift
 * kept from turning the camera or walking the player. 0 (the default): the pad's own values, as before */
static int16_t pad_raw[4];
static unsigned book_look_axes = 0x8080;
static void pad_pair(int16_t rx, int16_t ry, volatile uint8_t out[2]) {
	static float dz = -1; static uint64_t at; const uint64_t t = now_us();
	if (dz < 0 || t - at > 500000) { at = t; dz = (float)settings_float("stick_deadzone", 0.0); if (!(dz > 0)) dz = 0; if (dz > 0.5f) dz = 0.5f; }
	float x = rx / 32768.f, y = ry / 32768.f;
	float m = sqrtf(x*x + y*y);
	float k = !dz ? 1 : m <= dz ? 0 : (m - dz) / (1 - dz) / m;
	for (int i = 0; i < 2; i++) {
		long v = lroundf((i ? y : x) * k * 32768.f);
		if (v < -32768) v = -32768;
		if (v > 32767) v = 32767;
		out[i] = (uint8_t)((v + 32768) >> 8);
	}
}
static void pad_sticks(int only) {
	for (int s = 0; s < 4; s += 2)
		if (only < 0 || s == 2 * only) pad_pair(pad_raw[s], pad_raw[s+1], &sticks[s]);
}
/* Poll the opened controller after SDL pumps events. A held XInput stick may
 * produce no motion event when switching views or returning from a menu. */
static void book_poll_look(SDL_Gamepad *pad) {
	uint8_t look[2] = {128,128};
	if (pad && SDL_GamepadConnected(pad))
		pad_pair(SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX),
		         SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY), look);
	__atomic_store_n(&book_look_axes, look[0] | (look[1] << 8), __ATOMIC_RELAXED);
}
static int active;
static PresentPacing pacing;
static int self_paced;   /* a present mode that doesn't wait for vsync: the present loop paces itself */
static SDL_GPUPresentMode base_pm = SDL_GPU_PRESENTMODE_VSYNC;   /* the present mode chosen at start (frame generation asks for vsync while it is on) */
static volatile int touch_down, touch_x, touch_y;   /* the mouse as the front touch panel (1920x1088) */
/* Gamepad touch -- the agreed scheme (memory: input-touch-mapping-design): the triggers are L and R;
 * the bumpers are touch modifiers. A DS4/DualSense touchpad's fingers touch the front panel finger
 * for finger, or the rear one when RB is held as the finger lands (it stays on that panel until it
 * lifts). Holding LB (front) or RB (rear) on any pad turns the sticks into a cursor on that panel
 * (either one moves it) and Cross into the touch (hold to drag); the game sees both sticks centred meanwhile,
 * and a marker shows where the cursor is (overlay_marks). The right mouse button touches the rear
 * panel as the left one does the front. Panels: front 0..1919 x 0..1087, rear 0..1919 x 108..889
 * (display.c's sceTouchGetPanelInfo). Written by this thread, read by the game's through
 * window_touch_contacts. */
enum { TP_FINGERS = 2, REAR_Y0 = 108, REAR_Y1 = 889 };
static volatile int tp_down[TP_FINGERS], tp_port[TP_FINGERS], tp_x[TP_FINGERS], tp_y[TP_FINGERS];
/* a touchscreen's own fingers (screen_finger): the front panel where each touches the picture, the rear with RB held as it lands */
enum { ST_FINGERS = 6 };
static volatile int st_down[ST_FINGERS], st_port[ST_FINGERS], st_x[ST_FINGERS], st_y[ST_FINGERS]; static SDL_FingerID st_id[ST_FINGERS];
/* A contact the game must see. It reads the panels once a frame, and a trackpad's tap-to-click (or a quick tap of a touchpad)
 * goes down and up within a few milliseconds: between two reads, it touched nothing (LittleBigPlanet at 25-30 fps took
 * several taps to start). A release waits until the game has read the contact once and it has lasted TOUCH_MIN_US, a short
 * real tap's length; window_touch_contacts lifts it then, after reporting it */
#define TOUCH_MIN_US 60000
typedef struct { volatile int read, up; volatile uint64_t t0; } TouchHold;
static TouchHold hold_mouse[2], hold_tp[TP_FINGERS], hold_st[ST_FINGERS];   /* hold_mouse: the left button's front contact, the right's rear */
static uint64_t now_us(void);
static void hold_down(TouchHold *h) { h->read = 0; h->up = 0; h->t0 = now_us(); }
static int hold_release(TouchHold *h) { if (h->read && now_us() - h->t0 >= TOUCH_MIN_US) { h->up = 0; return 1; } h->up = 1; return 0; }   /* 1: lift it now */
static int hold_due(TouchHold *h) { h->read = 1; if (h->up && now_us() - h->t0 >= TOUCH_MIN_US) { h->up = 0; return 1; } return 0; }   /* a read reported it: 1 when its release is due */
extern int display_pstv_active(void);
static volatile int cursor_lock;
static int book_controls(void) {
	const char *title = getenv("RECOMP_TITLE");
	return title && (!strcmp(title, "PCSE00011") || !strcmp(title, "PCSB00115"));
}
static int book_launch_display(void) {
	FILE *file = fopen(BOOK_DISPLAY_FILE, "r");
	if (!file) return BOOK_DISPLAY_NATIVE;
	char name[32] = "";
	const int read = fscanf(file, "%31s", name);
	fclose(file);
	return read == 1 ? book_display_index(name) : BOOK_DISPLAY_NATIVE;
}
static int book_display_choice;
static int book_output_wide;
int window_get_book_display(void) { return book_display_choice; }
static volatile int cur_mode;              /* 0 off, 1 front (LB held), 2 rear (RB held) */
static volatile int cur_down, cur_x[2] = {960, 960}, cur_y[2] = {544, (REAR_Y0 + REAR_Y1) / 2};
/* Two cursors (two-finger gestures -- Killzone's valves): while a bumper is held, once BOTH sticks have moved the cursor
 * splits in two -- the left stick keeps the first, the right stick steers a second that starts where the first was -- and
 * the press (Cross, L2 or R2) puts both down. Until then either stick moves the one cursor, as before, so one-finger use
 * (menus, drawing) never grows a stray second touch. Reset when the bumper is let go. */
static volatile int cur2_on, cur2_x[2], cur2_y[2];
static int cur_used_l, cur_used_r;
/* A press lands at the last displayed position. Ignore brief stick bumps
 * during pickup, then rescale the remaining travel for fine placement. */
static uint64_t book_pickup_until;
static float book_cursor_gain(float mag, uint64_t now) {
	const float zone = .24f;
	if (now < book_pickup_until || mag <= zone) return 0;
	return (mag - zone) / ((1.f - zone) * mag);
}
static int book_cursor_stick(const float sv[2][2]) {
    float left = sv[0][0]*sv[0][0] + sv[0][1]*sv[0][1];
    float right = sv[1][0]*sv[1][0] + sv[1][1]*sv[1][1];
    return right > left;
}
static int cur_cross, cur_trig[2];   /* what holds the cursor touch down: Cross, L2, R2 (cur_down = any of them) */
static int trig_touch[2];            /* this trigger pressed a cursor touch: no L/R to the game until it is let go */
static volatile int mouse_rear_down, mouse_rear_x, mouse_rear_y;
static int lb_held, rb_held, ltrig_on, rtrig_on;   /* the pair that holds the touch cursor; the pair that is L and R (pad_second, pad_main) */
static int ptrig[2];                                /* the physical triggers past their press point (hysteresis) */
/* "shoulder_buttons" (shared): "triggers", the default: the triggers are the game's L and R and the bumpers the other pair
 * (the touch cursor; a PS TV's L2/R2); "bumpers": the other way round, as a PS TV's own pad has it. Read with the bindings
 * (kb_reload: at start and as the menu closes, when nothing is held) */
static int shoulders_swapped;
static volatile int pad_gyro;               /* the pad has a gyroscope and accelerometer streaming (motion.c) */
void motion_feed_accel(const float s[3], uint64_t t_ns); void motion_feed_gyro(const float s[3], uint64_t t_ns);
void motion_recenter(void); void motion_pause(void); void motion_lost(void); void motion_feed_virtual(float angle, uint64_t t_ns); int motion_use_virtual(int on, float *roll);
int window_gyro_present(void) { return pad_gyro; }
static SDL_Window *win;

/* ---- keyboard + mouse (settings "input_mode": auto | pad | kbm, default auto; "mouse_look" 1, "mouse_sens"
 * 1.0, "mouse_invert" 0, "bind_<action>" an SDL key name). auto: the scheme follows the device last used --
 * a bound key switches to keyboard+mouse, a pad button or stick back to the pad. With keyboard+mouse on
 * (and the menu closed, the window focused, Alt not held) the mouse is captured: its motion is the look,
 * the left button R (fire), the right L (aim); holding Alt frees the cursor, which is then the touch panel
 * as before (left button front, right rear). The keys are a PC layout by default (WASD the left stick,
 * Space Cross, ...), every one rebindable on the menu's Controls page.
 * The look: a game with a raw-look hook (hooks.c, e.g. uc_mouse_look) takes the motion each game frame
 * through window_mouse_delta and turns it into its camera directly, no stick curve in between; with no
 * such hook taking it (none for the game, or not in play) the motion is a right-stick stand-in instead.
 * The window thread writes, game threads read: the motion is two fixed-point accumulators, exchanged. */
static int kbm_auto;                       /* auto mode's current choice: 1 keyboard+mouse, 0 pad */
static char kbm_why[48];                   /* what made that choice last (logged as the scheme changes) */
static volatile int kbm_on, rel_on;
static uint64_t rel_since_us;              /* when the capture last began (rel_on) */        /* keyboard+mouse in use; the mouse captured (looking) */
static int mouse_dx_q8, mouse_dy_q8;       /* motion since a raw-look hook last took it, x256 (atomics) */
static int look_dx_q8, look_dy_q8;         /* the same motion, for the right-stick stand-in (this thread) */
static volatile uint64_t raw_taken_us;     /* when a raw-look hook last took the motion */
/* settings "mouse_left" / "mouse_right": the Vita button a captured mouse button presses (r, l, cross, circle, square, triangle, none) */
static uint32_t mouse_bit_named(const char *key, uint32_t def) {
	char b[16]; settings_str(key, "", b, sizeof b);
	static const struct { const char *n; uint32_t bit; } t[] = {{"r", 0x200}, {"l", 0x100}, {"cross", 0x4000}, {"circle", 0x2000}, {"square", 0x8000}, {"triangle", 0x1000}, {"none", 0}};
	for (unsigned i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(b, t[i].n)) return t[i].bit;
	return def;
}
static uint32_t mouse_lmb_bit = 0x200, mouse_rmb_bit = 0x100;
static int kbm_lmb, kbm_rmb;               /* captured mouse buttons held (R, L) */
/* Tilt (motion.c's virtual pad): Uncharted's balance beams and river slide are steered by tilting the Vita, and
 * keyboard and mouse have no gyro. In a tilt section (window_tilt_tick: the section's per-frame update, hooked in
 * hooks.c) movement is restricted, so the move-left/right keys (A / D) tilt -- easing to a full tilt while held,
 * back to level on release -- and a pad without a gyro tilts with its left stick; that stick's left/right is held
 * back from the game there (window_input). The mouse stays the look. A gyro pad in hand tilts itself. */
static volatile uint64_t tilt_tick_ns;     /* the game's last tilt-section tick (window_tilt_tick, any thread; SDL_GetTicksNS) */
static int tilt_section;                   /* in a tilt section: a tick within the last 0.25 s (this thread, each frame) */
static volatile int tilt_kind;             /* what the section is (window_tilt_tick): 1 a balance beam, 2 a slide -- the toast's wording */
static float tilt;                         /* radians, positive = the right side down */
#define TILT_MAX 0.70f                     /* ~40 degrees either way */
/* the game is in a tilt section this frame (a hook on the section's per-frame update, hooks.c): the section lasts
 * while these keep coming and lapses 0.25 s after the last (a paused game stops them too) */
void window_tilt_tick(int kind) { tilt_kind = kind; __atomic_store_n(&tilt_tick_ns, SDL_GetTicksNS(), __ATOMIC_RELAXED); }
enum { KB_MOVE_UP, KB_MOVE_DOWN, KB_MOVE_LEFT, KB_MOVE_RIGHT };   /* the first four bindings: the left stick */
typedef struct { const char *key, *label, *def; uint32_t bit; SDL_Keycode kc; int held; } KbBind;
static KbBind kb_binds[] = {
	{"bind_move_up", "Move forward (left stick)", "W", 0}, {"bind_move_down", "Move back", "S", 0},
	{"bind_move_left", "Move left", "A", 0}, {"bind_move_right", "Move right", "D", 0},
	{"bind_cross", "Cross", "Space", CROSS}, {"bind_circle", "Circle", "C", CIRCLE},
	{"bind_square", "Square", "F", SQUARE}, {"bind_triangle", "Triangle", "E", TRIANGLE},
	{"bind_l", "L (also the right mouse button)", "Q", LTRIG}, {"bind_r", "R (also the left mouse button)", "R", RTRIG},
	{"bind_start", "Start", "Return", START}, {"bind_select", "Select", "Tab", SELECT},
	{"bind_up", "D-pad up", "Up", UP}, {"bind_down", "D-pad down", "Down", DOWN},
	{"bind_left", "D-pad left", "Left", LEFT}, {"bind_right", "D-pad right", "Right", RIGHT},
	{"bind_mouse_look", "Toggle mouse look", "F11", 0},
	{"bind_quick_heal", "Quick heal", "none", 0},
    {"bind_slot1", "Backpack slot 1", "1", 0},
    {"bind_slot2", "Backpack slot 2", "2", 0},
    {"bind_slot3", "Backpack slot 3", "3", 0},
    {"bind_slot4", "Backpack slot 4", "4", 0},
    {"bind_slot5", "Backpack slot 5", "5", 0},
    {"bind_slot6", "Backpack slot 6", "6", 0},
    {"bind_slot7", "Backpack slot 7", "7", 0},
    {"bind_slot8", "Backpack slot 8", "8", 0},
    {"bind_slot9", "Toggle backpack", "9", 0},
};
enum { KB_N = (int)(sizeof kb_binds / sizeof kb_binds[0]), KB_SLOT1 = KB_N - 9, KB_MOUSE_LOOK = KB_SLOT1 - 2, KB_QUICK_HEAL = KB_SLOT1 - 1 };
static void tilt_section_update(void) {
	uint64_t t = __atomic_load_n(&tilt_tick_ns, __ATOMIC_RELAXED);
	int on = t && SDL_GetTicksNS() - t < 250000000ull;
	if (on && !tilt_section) {   /* what tilts, as a badge (overlay.cpp) */
		const char *title = tilt_kind == 2 ? "Slide" : "Balance", *verb = tilt_kind == 2 ? "steer" : "tilt";
		char msg[160];
		if (kbm_on) snprintf(msg, sizeof msg, "[%s] [%s] %s left / right", SDL_GetKeyName(kb_binds[KB_MOVE_LEFT].kc), SDL_GetKeyName(kb_binds[KB_MOVE_RIGHT].kc), verb);
		else if (!pad_gyro) snprintf(msg, sizeof msg, "Left stick: %s left / right", verb);
		else snprintf(msg, sizeof msg, "Tilt the controller to %s", verb);
		overlay_toast_titled(title, msg, 5.0);
	}
	tilt_section = on;
}
/* the controller's bindings (ui/padbind.h), read with the keyboard's in kb_reload */
static PadBinds pbind; static int pb_loaded;
static const char *pb_get(const char *key, void *u) { return settings_has(key) ? settings_str(key, "", (char *)u, 32) : NULL; }
/* a binding changes in the shared settings, or in this game's own file when it has its own ("bindings_own") */
static int binds_own(void) { return settings_int("bindings_own", 0) != 0; }
static void bind_put(const char *key, const char *v) { if (binds_own()) settings_set_own(key, v); else settings_set_str(key, v); }
static void kb_reload(void) {   /* the bindings from settings (at start, and when the menu closes: a rebind may have changed them) */
	for (int i = 0; i < KB_N; i++) {
		char b[48]; const char *name = settings_str(kb_binds[i].key, kb_binds[i].def, b, sizeof b);
		if (!strcmp(name, "none")) { kb_binds[i].kc = SDLK_UNKNOWN; continue; }
		SDL_Keycode k = SDL_GetKeyFromName(name);
		kb_binds[i].kc = k != SDLK_UNKNOWN ? k : SDL_GetKeyFromName(kb_binds[i].def);
	}
	/* The original attack keys still work outside the open bag. Respect
     * existing custom keys instead of shadowing unrelated actions. */
    for (int i=KB_SLOT1;i<KB_N;i++) {
        for (int j=0;j<i;j++) {
            if (kb_binds[i].kc != kb_binds[j].kc) continue;
            if (i==KB_SLOT1 && kb_binds[j].bit==SQUARE && kb_binds[i].kc==SDLK_1) continue;
            if (i==KB_SLOT1+1 && kb_binds[j].bit==TRIANGLE && kb_binds[i].kc==SDLK_2) continue;
            kb_binds[i].kc=SDLK_UNKNOWN;
        }
    }
    /* Preserve existing F11 bindings when upgrading. */
	for (int i = 0; i < KB_MOUSE_LOOK; i++)
		if (kb_binds[i].kc == kb_binds[KB_MOUSE_LOOK].kc) kb_binds[KB_MOUSE_LOOK].kc = SDLK_UNKNOWN;
	mouse_lmb_bit = mouse_bit_named("mouse_left", RTRIG); mouse_rmb_bit = mouse_bit_named("mouse_right", LTRIG);
	char sb[16]; shoulders_swapped = !strcmp(settings_str("shoulder_buttons", "triggers", sb, sizeof sb), "bumpers");
	char pb[32]; pb_resolve(&pbind, pb_get, pb, shoulders_swapped); pb_loaded = 1;
}
int window_kb_count(void) { return KB_N; }
const char *window_kb_label(int i) { return i >= 0 && i < KB_N ? kb_binds[i].label : ""; }
const char *window_kb_key_name(int i) { return i >= 0 && i < KB_N ? SDL_GetKeyName(kb_binds[i].kc) : ""; }
void window_kb_bind(int i, SDL_Keycode k) {   /* the menu's Rebind: that action now on that key (a key another action had is taken from it) */
	if (i < 0 || i >= KB_N || k == SDLK_UNKNOWN || k == SDLK_F10 || k == SDLK_ESCAPE) return;   /* (the menu's own keys stay the menu's) */
	for (int j = 0; j < KB_N; j++) if (j != i && kb_binds[j].kc == k) { kb_binds[j].kc = SDLK_UNKNOWN; bind_put(kb_binds[j].key, "none"); }
	kb_binds[i].kc = k; bind_put(kb_binds[i].key, SDL_GetKeyName(k)); settings_save();
}
void window_kb_reset(void) { for (int i = 0; i < KB_N; i++) bind_put(kb_binds[i].key, kb_binds[i].def); settings_save(); kb_reload(); }
/* the controller's side, for the Controls page (overlay.cpp): action a's input (an id: SDL_GamepadButton, or 32/33 the
 * triggers, -1 none). The page labels them with the pad's own names; the file has SDL's */
int window_pad_count(void) { return PBA_N; }
int window_pad_input(int a) { if (!pb_loaded) kb_reload(); return a >= 0 && a < PBA_N ? pbind.in[a] : PBI_NONE; }
static void pad_store(int a) { char k[24]; bind_put(pb_key(a, k, sizeof k), pb_input_name(pbind.in[a])); }
int window_pad_bind(int a, int input) {   /* the action that lost the input to it, -1 none */
	if (!pb_loaded) kb_reload();
	if (a == PBA_QUICK_HEAL && input == PBI_NONE) {
		pbind.in[a] = PBI_NONE;
		pad_store(a);
		settings_save();
		return -1;
	}
	PadBinds was = pbind; const int other = pb_set(&pbind, a, input);
	if (memcmp(&was, &pbind, sizeof pbind)) { pad_store(a); if (other >= 0) pad_store(other); settings_save(); }
	return other;
}
void window_pad_reset(void) {   /* every controller button back to the default (an empty value reads as the default, in the shared set or this game's own) */
	for (int a = 0; a < PBA_N; a++) { char k[24]; pb_key(a, k, sizeof k); if (binds_own()) settings_set_own(k, ""); else settings_set_str(k, ""); }
	settings_save(); kb_reload();
}
int window_binds_own(void) { return binds_own(); }
/* "Different buttons for this game": on, this game's file gets a copy of the buttons in use (keys and controller), which
 * the shared set no longer moves; off, that copy is dropped and the shared set reads again */
void window_binds_set_own(int on) {
	if (on == binds_own()) return;
	if (on) {
		if (!pb_loaded) kb_reload();
		settings_set_own("bindings_own", "1");
		for (int i = 0; i < KB_N; i++) settings_set_own(kb_binds[i].key, kb_binds[i].kc ? SDL_GetKeyName(kb_binds[i].kc) : "none");
		for (int a = 0; a < PBA_N; a++) pad_store(a);
	} else {
		for (int i = 0; i < KB_N; i++) settings_clear_own(kb_binds[i].key);
		for (int a = 0; a < PBA_N; a++) { char k[24]; settings_clear_own(pb_key(a, k, sizeof k)); }
		settings_clear_own("bindings_own");
	}
	settings_save(); kb_reload();
}
int window_kbm_active(void) { return kbm_on; }
/* a game's raw-look hook, once per game frame: the mouse's motion since its last call, in counts (y down),
 * and whether the mouse is looking at all (0: nothing to apply, the deltas are 0) */
/* RECOMP_INPUT_MOUSE="from-to:dx,dy;...": mouse counts per call over presented-frame ranges -- a headless
 * test's mouse (the raw-look hooks), as RECOMP_INPUT_STICKS is its sticks (display.c) */
extern uint64_t display_frames(void);
static int mouse_script(float *ix, float *iy) {
	static const char *s = (const char *)-1; if (s == (const char *)-1) s = getenv("RECOMP_INPUT_MOUSE");
	int hit = 0; uint64_t f = display_frames();
	for (const char *q = s; q && *q; ) {
		unsigned long a = strtoul(q, (char **)&q, 10), z = a; float vx = 0, vy = 0;
		if (*q == '-') z = strtoul(q + 1, (char **)&q, 10);
		if (*q == ':') { vx = strtof(q + 1, (char **)&q); if (*q == ',') vy = strtof(q + 1, (char **)&q); }
		if (f >= a && f <= z) { *ix += vx; *iy += vy; hit = 1; }
		if (*q == ';') q++; else break;
	}
	return hit;
}
int window_mouse_delta(float *dx, float *dy) {
	int x = __atomic_exchange_n(&mouse_dx_q8, 0, __ATOMIC_RELAXED), y = __atomic_exchange_n(&mouse_dy_q8, 0, __ATOMIC_RELAXED);
	raw_taken_us = now_us();
	float ix = 0, iy = 0; int scripted = mouse_script(&ix, &iy);
	if (!rel_on && !scripted) { *dx = *dy = 0; return 0; }
	*dx = (rel_on ? x / 256.0f : 0) + ix; *dy = (rel_on ? y / 256.0f : 0) + iy; return 1;
}
float window_mouse_sens(void) { return (float)settings_float("mouse_sens", 1.0); }
int window_mouse_invert(void) { return settings_int("mouse_invert", 0) != 0; }
/* direct mouse aim (raw look: a game's hook writing mouse counts into its camera, hooks.c), the menu's Mouse aim and F8
 * live (setting raw_look): on by default in a played run -- a game with no such hook, or a hook not in play, leaves the
 * motion to the stick stand-in above by itself, so it never takes the mouse look away. Off: always the stand-in, which
 * the stick's own curve and speed make stepped and late (a fresh install's Killzone, 2026-10-22). A scripted run
 * (RECOMP_HEADLESS) keeps the stand-in, as its recorded input was made with */
static int raw_look = -1;
int window_raw_look(void) {
	if (raw_look < 0) raw_look = getenv("RECOMP_RAW_LOOK") ? atoi(getenv("RECOMP_RAW_LOOK")) != 0 : settings_int("raw_look", getenv("RECOMP_HEADLESS") ? 0 : 1) != 0;   /* (RECOMP_RAW_LOOK: a test's) */
	return raw_look;
}
void window_set_raw_look(int on) { raw_look = on != 0; settings_set_int("raw_look", raw_look); settings_save(); }
static void raw_look_toggle(void) {
	window_set_raw_look(!window_raw_look());
	overlay_toast_titled("Mouse aim", raw_look ? "Direct: the game turns as far as the mouse moves [F8]" : "Stick: the mouse drives the right stick [F8]", 3.0);
}
int window_key_action(SDL_Keycode k) { for (int i = 0; i < KB_N; i++) if (kb_binds[i].kc == k && k != SDLK_UNKNOWN) return i; return -1; }

/* ---- aspect modes (the overlay's Display page, settings key "aspect"): how the Vita's 960x544
 * picture meets a window of any other shape. fit (today's default): letterbox, the whole picture
 * visible, bars where it doesn't reach. stretch: fills the window, non-uniform scale, no bars, the
 * picture distorted. fill: uniform scale to cover the window with no bars, cropping whatever
 * overhangs on one axis, centred. One function computes both rects (the window.c present loop's
 * blit source/destination AND mouse_to_touch's inverse of it) so a touch always lands under the
 * pixel it looks like it's under, in every mode -- see present_rect's own comment. */
enum { ASPECT_FIT, ASPECT_STRETCH, ASPECT_FILL };
static int aspect_mode = ASPECT_FIT;
static const char *aspect_name(int m) { return m == ASPECT_STRETCH ? "stretch" : m == ASPECT_FILL ? "fill" : "fit"; }
int window_get_aspect(void) { return aspect_mode; }
void window_set_aspect(int mode) {
	if (mode < ASPECT_FIT || mode > ASPECT_FILL) return;
	aspect_mode = mode;
	settings_set_str("aspect", aspect_name(mode)); settings_save();
}
int window_get_fullscreen(void) { return win && (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0; }
/* Fullscreen renders at the display's own resolution: the integer render scale whose picture first covers the screen (4x at
 * 2160p, 2x at 1080p, 3x at 1440p), the picture letterboxed at its own shape as ever. The scale in the window comes back on the
 * way out; it is kept in "windowed_render_scale" so a quit in fullscreen doesn't leave the window at 4x next time. */
extern int gfx_gpu_render_scale_wanted(void), gfx_gpu_render_scale_max(void); extern void gfx_gpu_render_scale_request(int n);
#ifdef __APPLE__
#include "book_adaptive.h"
static BookAdaptive native_scale;
static int book_pacing, producer_late;
static uint64_t scale_since;
static int scale_frames, scale_late;
static void native_feedback(int fresh, uint64_t fence, int paused) {
    if (!native_scale.ceiling) return;
    uint64_t now = now_us();
    if (paused) {
        scale_since = now;
        scale_frames = scale_late = native_scale.slow = native_scale.fast = 0;
        return;
    }
    if (fresh) {
        ++scale_frames;
        int behind = __atomic_exchange_n(&producer_late, 0, __ATOMIC_RELAXED);
        if (fence > 14000 || behind) ++scale_late;
    }
    if (now - scale_since < 1000000) return;
    int n = book_scale_sample(&native_scale, gfx_gpu_render_scale_wanted(), scale_frames, scale_late);
    if (n) {
        fprintf(stderr, "    Native: %d/%d frames under GPU pressure, adjusting to %dx\n", scale_late, scale_frames, n);
        gfx_gpu_render_scale_request(n);
    }
    scale_since = now;
    scale_frames = scale_late = 0;
}
#endif
static void fullscreen_render_scale(int on) {
#ifdef __APPLE__
    native_scale = (BookAdaptive){0};
    scale_frames = scale_late = 0;
    scale_since = now_us();
#endif
	if (on && win) {
		const SDL_DisplayMode *dm = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(win));
		if (!dm) return;
		float d = dm->pixel_density > 0 ? dm->pixel_density : 1.0f, kx = dm->w * d / 960.0f, ky = dm->h * d / 544.0f, k = kx < ky ? kx : ky;
		int n = (int)ceilf(k - 0.05f), mx = gfx_gpu_render_scale_max();
		if (n < 1) n = 1; if (n > mx) n = mx;
		#ifdef __APPLE__
        if (book_controls() && settings_int("adaptive_native", 1)) {
            native_scale = (BookAdaptive){.ceiling=n, .current=n};
            fprintf(stderr, "    Native: adaptive render scale enabled up to %dx\n", n);
        }
#endif
        if (!settings_int("windowed_render_scale", 0)) { settings_set_int("windowed_render_scale", gfx_gpu_render_scale_wanted()); settings_save(); }
		fprintf(stderr, "    fullscreen: display %dx%d: render scale %d (%dx%d)\n", (int)(dm->w * d), (int)(dm->h * d), n, 960 * n, 544 * n);
		gfx_gpu_render_scale_request(n);
	} else if (!on) {
		int n = settings_int("windowed_render_scale", 0);
		if (n > 0) { fprintf(stderr, "    windowed: render scale %d\n", n); gfx_gpu_render_scale_request(n); settings_set_int("windowed_render_scale", 0); settings_save(); }
	}
}
void window_set_fullscreen(int on) {
	if (win) SDL_SetWindowFullscreen(win, on != 0);
	fullscreen_render_scale(on != 0);
	settings_set_int("fullscreen", on != 0); settings_save();
}

static int window_resize_pixels(int width, int height) {
	float density = SDL_GetWindowPixelDensity(win);
	if (!(density > 0)) density = 1;
	return SDL_SetWindowSize(win, (int)lroundf(width / density), (int)lroundf(height / density));
}

static int book_output_is_16_10(int mode) {
	int w = book_displays[mode].width, h = book_displays[mode].height;
	if (mode == BOOK_DISPLAY_NATIVE) {
		const SDL_DisplayMode *desktop = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(win));
		if (desktop) { w = desktop->w; h = desktop->h; }
	}
	return w > 0 && w * 10 == h * 16;
}

static void book_set_camera_for_output(int mode) {
	int wide = book_output_is_16_10(mode);
	__atomic_store_n(&book_output_wide, wide, __ATOMIC_RELAXED);
	settings_set_own("aspect_ratio", "auto");
	if (wide) {
		aspect_mode = ASPECT_FIT;
		settings_set_own("aspect", "fit");
	}
}

/* An explicit output choice applies now and becomes Setup's saved choice.
 * 1 means saved, 0 means the window change failed, -1 means applied for this session. */
int window_set_book_display(int mode) {
	if (!win || !book_controls() || mode < 0 || mode >= BOOK_DISPLAY_COUNT) return 0;
	const int width = book_displays[mode].width, height = book_displays[mode].height;
	const int was_fullscreen = window_get_fullscreen(), desktop = mode == BOOK_DISPLAY_NATIVE;
	if (desktop != was_fullscreen && !SDL_SetWindowFullscreen(win, desktop)) return 0;
	if (width && !window_resize_pixels(width, height)) {
		if (was_fullscreen) SDL_SetWindowFullscreen(win, true);
		return 0;
	}
	if (desktop != was_fullscreen) fullscreen_render_scale(desktop);
	settings_set_int("fullscreen", desktop);
	book_set_camera_for_output(mode);
	settings_save();
	book_display_choice = mode;
	char temp[64];
	snprintf(temp, sizeof temp, BOOK_DISPLAY_FILE ".%ld.tmp", (long)getpid());
	FILE *out = fopen(temp, "w");
	if (!out) return -1;
	const int written = fprintf(out, "%s\n", book_displays[mode].name) >= 0;
	if (fclose(out) == 0 && written && rename(temp, BOOK_DISPLAY_FILE) == 0) return 1;
	remove(temp);
	return -1;
}
/* ---- wider aspect ratios (settings "aspect_ratio": native | 21:9 | 32:9 | window): the factor k the game's
 * horizontal view is widened by -- its camera hook (hooks.c, aspect_widen) builds the projection that
 * much wider into the same 960x544 frame, and the window shows that frame k times wider than native.
 * Only for a game whose conf declares such a hook (RECOMP_ASPECT_HOOK=1 in its RUN_ENV): without one the
 * picture would only be stretched. 1 = native (960:544, 1.765:1). */
static volatile uint32_t win_pw, win_ph;   /* the swapchain's size in pixels, as the present loop last saw it */
int window_aspect_supported(void) { static int v = -1; if (v < 0) { const char *e = getenv("RECOMP_ASPECT_HOOK"); v = e && *e == '1'; } return v; }
static void aspect_ratio_setting(char b[16], const char *fallback) {
	static const char *env = (const char *)-1; if (env == (const char *)-1) env = getenv("RECOMP_ASPECT");   /* (read once: this runs per draw) */
	if (env) snprintf(b, 16, "%s", env); else settings_str("aspect_ratio", fallback, b, 16);
}
float window_aspect_widen(void) {
	if (!window_aspect_supported()) return 1.0f;
	char b[16];
	aspect_ratio_setting(b, "native");
	const float native = 960.0f / 544.0f;
	float a = !strcmp(b, "21:9") ? 21.0f / 9.0f : !strcmp(b, "32:9") ? 32.0f / 9.0f : 0;
	if (!strcmp(b, "window") && win_pw && win_ph) a = (float)win_pw / (float)win_ph;
	float k = a > 0 ? a / native : 1.0f;
	return k < 1.02f ? 1.0f : k > 2.5f ? 2.5f : k;   /* narrower than native: native (letterboxed as before) */
}

/* Book of Memories keeps the horizontal projection and opens the vertical one.
 * The same ratio compresses the camera's Y in the guest frame and restores
 * its proportions when that full frame is presented at 16:10. */
float window_book_vertical_projection(void) {
	char ratio[16];
	if (!book_controls()) return 1.0f;
	aspect_ratio_setting(ratio, "auto");
	if (!strcmp(ratio, "16:9")) return (16.0f / 9.0f) / (960.0f / 544.0f);
	int wide = !strcmp(ratio, "16:10") ||
	           (!strcmp(ratio, "auto") && __atomic_load_n(&book_output_wide, __ATOMIC_RELAXED));
	return wide ? (16.0f / 10.0f) / (960.0f / 544.0f) : 1.0f;
}

static uint64_t book_view_frame;
static int book_camera_recent(uint64_t frame) {
	uint64_t seen = __atomic_load_n(&book_view_frame, __ATOMIC_RELAXED);
	return seen && frame - seen <= 4;
}
/* Searching a cabinet pauses the camera, but the world and backpack
 * are still drawn under the item panel. Keep the gameplay presentation
 * for as long as that HUD is refreshed. Never extend gameplay input,
 * targeting, or camera effects just because the HUD is visible. */
static uint64_t book_bag_frame;
static int book_world_visible(void) {
    uint64_t bag = __atomic_load_n(&book_bag_frame, __ATOMIC_RELAXED) >> 4;
    uint64_t frame = display_frames();
    return book_camera_recent(frame) || (bag && frame >= bag && frame - bag <= 2);
}
/* Journal frames already contain a centered book over the full-height world.
 * Other menus still arrive as a single finished image. */
static int book_page;
void window_book_page(int alpha) { __atomic_store_n(&book_page, alpha, __ATOMIC_RELAXED); }
static int book_page_active(void) { return __atomic_load_n(&book_page, __ATOMIC_RELAXED); }
int window_book_layers(void) {
    return window_book_vertical_projection() < 1.f && settings_int("book_hud_16_10", 2) == 2;
}
static int book_center_menu(void) {
    return !book_page_active() && window_book_layers() && !book_world_visible();
}
static float picture_aspect(void) {
	return (960.0f / 544.0f) * window_aspect_widen() * window_book_vertical_projection();
}
/* the visible source sub-rect (sx,sy,sw,sh: fit/stretch show it all; fill crops it, centred, to the
 * window's own aspect) and where it lands in the window (dx,dy,dw,dh) -- source and window sizes in
 * any consistent unit (window points for mouse_to_touch's 960x544; actual texture pixels, which may
 * be render-scaled, for the present loop's blit): the aspect ratio is the same either way (960:544),
 * so both callers get the same rects as fractions of their own inputs. */
static void present_rect(float ww, float wh, float sw, float sh,
                          float *sx, float *sy, float *sw_out, float *sh_out,
                          float *dx, float *dy, float *dw, float *dh) {
	if (book_center_menu()) {
		*sx = *sy = 0; *sw_out = sw; *sh_out = sh;
		*dw = fminf(ww, wh * (16.0f / 9.0f)); *dh = *dw * (9.0f / 16.0f);
		*dx = (ww - *dw) * 0.5f; *dy = (wh - *dh) * 0.5f;
		return;
	}
	switch (aspect_mode) {
	case ASPECT_STRETCH:
		*sx = 0; *sy = 0; *sw_out = sw; *sh_out = sh;
		*dx = 0; *dy = 0; *dw = ww; *dh = wh;
		break;
	case ASPECT_FILL: {
		float wa = ww / wh, sa = picture_aspect();
		if (wa > sa) { *sw_out = sw; *sh_out = sh * sa / wa; *sx = 0; *sy = (sh - *sh_out) * 0.5f; }
		else { *sh_out = sh; *sw_out = sw * wa / sa; *sy = 0; *sx = (sw - *sw_out) * 0.5f; }
		*dx = 0; *dy = 0; *dw = ww; *dh = wh;
		break;
	}
	default: {   /* ASPECT_FIT: the whole frame, letterboxed, shown window_aspect_widen() times wider than native */
		float ew = sh * picture_aspect();
		float s = ww / ew < wh / sh ? ww / ew : wh / sh;
		*sx = 0; *sy = 0; *sw_out = sw; *sh_out = sh;
		*dw = ew * s; *dh = sh * s; *dx = (ww - *dw) * 0.5f; *dy = (wh - *dh) * 0.5f;
	}
	}
}
/* Only copy camera-relative coordinates across threads. The UI never
 * holds a guest pointer and draws against the current fit/crop rectangle. */
static pthread_mutex_t target_mutex = PTHREAD_MUTEX_INITIALIZER;
#include "../gfx/book_fog.h"
static float target_x, target_y, target_z, projection_x, projection_y, target_pitch;
static uint64_t target_frame;
static BookFogCamera fog_camera;
static uint64_t fog_camera_frame;

void window_book_set_fog_camera(const float *position, const float *rotation, const float *player) {
    const float pitch = rotation[0], yaw = rotation[1];
    float forward = (player[0] - position[0]) * sinf(yaw) + (player[2] - position[2]) * cosf(yaw);
    float distance = forward * cosf(pitch) - (player[1] - position[1] - 1.0f) * sinf(pitch);
    if (!(distance > 0.0f && distance < 100.0f)) return;
    pthread_mutex_lock(&target_mutex);
    memcpy(fog_camera.position, position, sizeof fog_camera.position);
    fog_camera.pitch = pitch;
    fog_camera.yaw = yaw;
    fog_camera.player_depth = distance;
    fog_camera_frame = display_frames();
    pthread_mutex_unlock(&target_mutex);
}

int window_book_fog_camera(BookFogCamera *camera) {
    if (!book_world_visible()) return 0;
    const uint64_t frame = display_frames();
    const uint64_t bag = __atomic_load_n(&book_bag_frame, __ATOMIC_RELAXED) >> 4;
    pthread_mutex_lock(&target_mutex);
    int ready = fog_camera_frame && projection_x > 0 && projection_y > 0 &&
        (frame - fog_camera_frame <= 4 || (bag && frame - bag <= 2));
    if (ready) {
        *camera = fog_camera;
        camera->projection[0] = projection_x;
        camera->projection[1] = projection_y;
    }
    pthread_mutex_unlock(&target_mutex);
    return ready;
}

void window_book_projection(float x, float y) {
    if (!(x > 0.1f && x < 5 && y > 0.1f && y < 8)) return;
    pthread_mutex_lock(&target_mutex);
    projection_x = x;
    projection_y = y;
    pthread_mutex_unlock(&target_mutex);
}
void window_book_target(const float *p, const float *camera, float yaw, float pitch) {
    float x = p[0] - camera[0], y = p[1] + .14f - camera[1], z = p[2] - camera[2];
    float forward = x * sinf(yaw) + z * cosf(yaw);
    pthread_mutex_lock(&target_mutex);
    target_x = x * cosf(yaw) - z * sinf(yaw);
    target_y = y * cosf(pitch) + forward * sinf(pitch);
    target_z = forward * cosf(pitch) - y * sinf(pitch);
    target_pitch = pitch;
    target_frame = display_frames();
    pthread_mutex_unlock(&target_mutex);
}
int window_book_ring(float width, float height, float *out) {
    pthread_mutex_lock(&target_mutex);
    float x = target_x, y = target_y, z = target_z, px = projection_x, py = projection_y, pitch = target_pitch;
    uint64_t frame = target_frame;
    pthread_mutex_unlock(&target_mutex);
    if (!frame || display_frames() - frame > 2 || !(z > 1 && px > 0 && py > 0)) return 0;
    float sx,sy,sw,sh,dx,dy,dw,dh;
    present_rect(width,height,960,544,&sx,&sy,&sw,&sh,&dx,&dy,&dw,&dh);
    float u = 480 * (1 + px*x/z), v = 272 * (1 - py*y/z);
    if (!(u >= sx && u <= sx+sw && v >= sy && v <= sy+sh)) return 0;
    out[0] = dx + (u-sx)*dw/sw;
    out[1] = dy + (v-sy)*dh/sh;
    out[2] = fminf(.13f*dw, fmaxf(.015f*dw, 480*px*1.55f/z*dw/sw));
    out[3] = out[2] * fmaxf(.22f, sinf(pitch));
    return 1;
}
/* Follow the actual fit/crop rectangle, including resizes and high DPI. */
int window_book_borders(float width, float height, float *top, float *bottom) {
    int page = book_page_active();
    if (!page) return 0;
    float x,y,w,h,dx,dy,dw,dh;
    present_rect(width,height,960,544,&x,&y,&w,&h,&dx,&dy,&dw,&dh);
    *top = dy + (.05f * 544 - y) * dh / h;
    *bottom = dy + (.95f * 544 - y) * dh / h;
    return page - 1;
}
/* the mouse (window points) as a front-panel position, through present_rect's own picture (fit,
 * stretch or filled and cropped). Outside the visible picture: 0, unless clamping a drag to its
 * edge. present_rect's source rect is in 960x544 "screen" points; the touch panel is exactly double
 * that in both axes (1920x1088), as the hardware's panel is to its screen. */
static int mouse_to_touch(float mx, float my, int clamp, int *tx, int *ty) {
	int w = 0, h = 0; SDL_GetWindowSize(win, &w, &h);
	if (w <= 0 || h <= 0) return 0;
	float sx, sy, sw, sh, dx, dy, dw, dh;
	present_rect((float)w, (float)h, 960.f, 544.f, &sx, &sy, &sw, &sh, &dx, &dy, &dw, &dh);
	float u = (mx - dx) / dw, v = (my - dy) / dh;
	if (!clamp && (u < 0 || u >= 1 || v < 0 || v >= 1)) return 0;
	u = u < 0 ? 0 : u > 0.9999f ? 0.9999f : u; v = v < 0 ? 0 : v > 0.9999f ? 0.9999f : v;
	float px = sx + u * sw, py = sy + v * sh;   /* a point in the 960x544 screen, inside the visible crop */
	if (book_page_active() && !clamp && (py < .05f * 544 || py >= .95f * 544)) return 0;
    *tx = (int)(px * 2.f); *ty = (int)(py * 2.f);
	return 1;
}

/* the inverse, for drawing a touch where it lands: a panel point (front coordinates; the rear panel's
 * are the same space) to window points */
static void touch_to_point(int tx, int ty, float *x, float *y) {
	int w = 0, h = 0; SDL_GetWindowSize(win, &w, &h);
	float sx, sy, sw, sh, dx, dy, dw, dh;
	present_rect((float)w, (float)h, 960.f, 544.f, &sx, &sy, &sw, &sh, &dx, &dy, &dw, &dh);
	*x = dx + (tx * 0.5f - sx) / sw * dw; *y = dy + (ty * 0.5f - sy) / sh * dh;
}

/* ---- the Controls page (read-only): the GAME's controls -- the mappings kb_binds (the defaults; rebindable)/pad_bit (below) and
 * mouse_to_touch (above) actually implement, kept here as one small table so the overlay can show them
 * without reaching into this file's own logic. Keep in sync with those if a binding changes. The host's
 * own hotkeys (F1, F2, F10, F12, Guide, R3, the menu bar) are overlay.cpp's shortcuts table: keep that in
 * sync with the event loop below. */
static const char *const ctrl_rows[][3] = {
	{"Left / right stick", "WASD / the mouse", "Left / right stick"},
	{"Front touch panel", "Left mouse button (click, drag); hold Alt first while the mouse looks; a swipe prompt: just drag; a two-finger turn: hold and drag down / up; a touchscreen: touch the picture", ""},
	{"Rear touch panel", "Right mouse button (click, drag); hold Alt first while the mouse looks; a touchscreen: touch with the rear cursor button held", ""},
	{"Motion sensor (tilt, aim)", "--", ""},
	{"A PS TV layout's L2 / R2 / L3 / R3 (controller only)", "--", ""},
};
/* the pad column is made from the bindings, named by the page's labeller (overlay.cpp: the pad's own names) */
static const char *(*pad_labeller)(int input);
void window_set_pad_labeller(const char *(*f)(int input)) { pad_labeller = f; }
extern int display_pstv_looked(void);
int window_controls_count(void) { return (int)(sizeof ctrl_rows / sizeof ctrl_rows[0]) - !display_pstv_looked(); }   /* (the last row: a PS TV layout's, only in a game that has one) */
void window_controls_row(int i, const char **action, const char **key, const char **pad) {
	static char buf[5][320];
	if (i < 0 || i >= window_controls_count()) { *action = *key = *pad = ""; return; }
	*action = ctrl_rows[i][0]; *key = ctrl_rows[i][1]; *pad = ctrl_rows[i][2];
	if (!pb_loaded) kb_reload();
	#define LAB(a) (pad_labeller ? pad_labeller(pbind.in[a]) : pb_input_name(pbind.in[a]))
	if (i == 1 || i == 2) {
		const int rear = i == 2;
		snprintf(buf[i], sizeof buf[i], "Touchpad; or hold %s: a stick + %s / %s / %s (both sticks: two fingers)%s", LAB(rear ? PBA_R2 : PBA_L2), LAB(PBA_CROSS), LAB(PBA_L), LAB(PBA_R),
		         rear ? "" : "; a two-finger turn: both sticks out, rolled");
		if (book_controls() && !display_pstv_active())
			snprintf(buf[i], sizeof buf[i], "%s toggles right-stick cursor. Hold %s and aim with either stick. Hold %s, %s or %s to drag. Release to drop.",
			         LAB(rear ? PBA_R3 : PBA_L3), LAB(rear ? PBA_R2 : PBA_L2), LAB(PBA_CROSS), LAB(PBA_L), LAB(PBA_R));
		if (book_controls() && !display_pstv_active() && (settings_int("book_camera_clicks", 0) || (rear && settings_int("book_r3_lock", 0))))
			snprintf(buf[i], sizeof buf[i], "Hold %s and click %s to lock. Click either stick to exit.",
			         LAB(rear ? PBA_R2 : PBA_L2), LAB(rear ? PBA_R3 : PBA_L3));
		*pad = buf[i];
	} else if (i == 3) { snprintf(buf[i], sizeof buf[i], "Gyro (DS4/DualSense); %s recentres", LAB(PBA_R3)); *pad = buf[i]; }
	else if (i == 4) { snprintf(buf[i], sizeof buf[i], "%s / %s / %s / %s", LAB(PBA_L2), LAB(PBA_R2), LAB(PBA_L3), LAB(PBA_R3)); *pad = buf[i]; }
	#undef LAB
}
int window_touch(int *x, int *y) { *x = touch_x; *y = touch_y; return touch_down; }
/* A game hook's word that the game wants a front-panel swipe now (Killzone: a brutal melee / interrogation gesture window):
 * with the mouse captured (keyboard + mouse), the left button then drags a touch instead of firing -- from the panel's
 * centre, moved by the mouse's motion -- so a quick drag lands inside the window. Without it a swipe meant Alt for the
 * cursor, finding the spot, then dragging, and the window was over (found in testing, 2026-10-19). Valid for 200 ms a call. */
static uint64_t gesture_hint_ns;
void window_touch_gesture_hint(void) { __atomic_store_n(&gesture_hint_ns, SDL_GetTicksNS(), __ATOMIC_RELAXED); }
/* (never in a PS TV layout: no touch screen there, and its prompts want the stick itself, which a swipe would have muted) */
static int gesture_wanted(void) { uint64_t t = __atomic_load_n(&gesture_hint_ns, __ATOMIC_RELAXED); return t && SDL_GetTicksNS() - t < 200000000ull && !display_pstv_active(); }
static int gesture_drag;   /* the left button is dragging a touch (gesture_wanted when it went down) */
/* ... and with a pad: while the window is open a flick of the right stick is a swipe that way -- a touch from the panel's centre
 * 450 points out over 80 ms (the stick muted for the game meanwhile). Pressing a bumper, moving the cursor and dragging with
 * Cross never fit a 0.8 s interrogation window (found in testing, 2026-10-20). Another flick needs the stick back near the centre. */
static volatile int flick_down, flick_x, flick_y;
static uint64_t gesture_t0;
/* A game hook's word that the game wants a two-finger twist now (Killzone: a valve or an explosive being planted -- two
 * touches anywhere on the front panel, turned by how much the line between them turns). The pad: each stick is a thumb
 * on the wheel -- its finger sits out from the panel's centre the way the stick points, so both sticks pushed apart and rolled
 * the same way turn the line between them (one stick rolled around the other at rest does too); the fingers are down while
 * either stick is out, and the game sees the sticks centred meanwhile. Keyboard + mouse: the left button grips (two fingers
 * either side of the centre) and dragging down turns them clockwise, up anticlockwise; the camera stays. Settled on this
 * design, 2026-10-20 (two cursors with a press held made rolling them around each other too fiddly). Valid for 200 ms a call. */
static uint64_t twist_hint_ns;
void window_touch_twist_hint(void) { __atomic_store_n(&twist_hint_ns, SDL_GetTicksNS(), __ATOMIC_RELAXED); }
static int twist_wanted(void) { uint64_t t = __atomic_load_n(&twist_hint_ns, __ATOMIC_RELAXED); return t && SDL_GetTicksNS() - t < 200000000ull && !display_pstv_active(); }   /* (nor this) */
static volatile int twist_down, twist_x[2], twist_y[2];
static int twist_drag, twist_pad;   /* the left button / the sticks hold the twist's fingers down */
static float twist_ang;             /* the left button's twist: radians, clockwise on the panel */
static void twist_place(float a) {  /* the left button's two fingers, 300 points either side of the centre at angle a */
	const int dx = (int)lroundf(cosf(a) * 300), dy = (int)lroundf(sinf(a) * 300);
	twist_x[0] = 960 - dx; twist_y[0] = 544 - dy; twist_x[1] = 960 + dx; twist_y[1] = 544 + dy;
}
/* every contact on a panel now (port 0 front, 1 rear), each with a key that stays the same while
 * it's held (display.c gives each new key a new report id): 1 the mouse, 2 / 3 the bumper cursors, 4 a flick,
 * 5 / 6 a twist, 10+n touchpad finger n, 20+n touchscreen finger n. Returns how many, at most `max`. */
/* Book of Memories stretches the active rear strip over the full picture.
 * Keep the controller cursors in screen space until reporting a contact. */
static int cursor_panel_y(int port, int y) {
	if (!port || !book_controls()) return y;
	return REAR_Y0 + y * (REAR_Y1 - REAR_Y0 + 1) / 1088;
}
/* A health pack is a normal front-panel tap. Only accept the chord while
 * the game has recently updated the local player's gameplay camera. */
/* One atomic value keeps the start frame and the requested slot together.
 * Low four bits hold slots 0..7, the bag button, Quick heal or starter slots. */
static uint64_t book_tap_state;
static int book_heal_held;
static int book_bag_held, book_bag_modifier_consumed;
static unsigned book_bag_consumed;
void window_book_bag_drawn(unsigned slots) {
    __atomic_store_n(&book_bag_frame, (display_frames()<<4) | slots, __ATOMIC_RELAXED);
}
static int book_in_play(uint64_t frame) {
	return book_camera_recent(frame) && !overlay_is_open() && !overlay_dialog_active();
}
float window_book_hud_projection(void) {
	float scale = window_book_vertical_projection();
	if (scale >= 1.0f) return 1.0f;
	/* The separate menu presentation path already handles its own input. */
	int mode = settings_int("book_hud_16_10", 2);
	if (mode == 0) return 1.0f;
	if (!book_world_visible()) return 1.0f;
    if (mode == 1) return !overlay_is_open() && !overlay_dialog_active() ? scale : 1.0f;
	return 0.9f;  /* (16:10) / (16:9), independent of the 960x544 camera */
}
int window_book_custom_hud(void) {
	return book_controls() && book_world_visible() && settings_int("book_hud_custom",0) &&
	       (window_book_vertical_projection() >= 1.f || settings_int("book_hud_16_10",2) == 2);
}
static int last_touch_key[2];   /* the input behind each panel's latest contact (window_last_touch_key) */
int window_last_touch_key(int port) { return last_touch_key[port & 1]; }
int window_touch_contacts(int port, int *keys, int *xs, int *ys, int max) {
	int n = 0;
	#define ADD(k, x, y) do { if (n < max) { keys[n] = (k); xs[n] = (x); ys[n] = (y); n++; } } while (0)
	if (port == 0 && touch_down) { ADD(1, touch_x, touch_y); if (hold_due(&hold_mouse[0])) touch_down = 0; }
	if (port == 1 && mouse_rear_down) { ADD(1, mouse_rear_x, mouse_rear_y); if (hold_due(&hold_mouse[1])) mouse_rear_down = 0; }
	if (cur_down && cur_mode == port + 1) ADD(2, cur_x[port], cursor_panel_y(port, cur_y[port]));
	if (cur_down && cur2_on && cur_mode == port + 1) ADD(3, cur2_x[port], cursor_panel_y(port, cur2_y[port]));   /* (the second cursor: key 3) */
	if (port == 0 && flick_down) ADD(4, flick_x, flick_y);   /* (a right-stick flick's swipe: key 4) */
	if (port == 0 && twist_down) { ADD(5, twist_x[0], twist_y[0]); ADD(6, twist_x[1], twist_y[1]); }   /* (a twist's two fingers: keys 5, 6) */
	for (int i = 0; i < TP_FINGERS; i++) if (tp_down[i] && tp_port[i] == port) { ADD(10 + i, tp_x[i], tp_y[i]); if (hold_due(&hold_tp[i])) tp_down[i] = 0; }
	for (int i = 0; i < ST_FINGERS; i++) if (st_down[i] && st_port[i] == port) { ADD(20 + i, st_x[i], st_y[i]); if (hold_due(&hold_st[i])) st_down[i] = 0; }   /* (a touchscreen's fingers: keys 20+) */
	if (port == 0) {
		int page = book_page_active();
        if (n && page) {
            for (int i = 0; i < n; i++)
                if (keys[i] != 4 && keys[i] != 5 && keys[i] != 6)
                    ys[i] = (int)fminf(1087.f, fmaxf(0.f, (ys[i] - 544.f) / .9f + 544.5f));
        } else if (n && window_book_hud_projection() < 1.0f)
			for (int i = 0; i < n; i++)
				if (keys[i] != 4 && keys[i] != 5 && keys[i] != 6) ys[i] = gfx_book_hud_touch_y(xs[i], ys[i]);
		if (n && !page && window_book_custom_hud()) {
			BookLayout layout = book_read_layout();
			int kept = 0;
			for (int i=0;i<n;i++) {
				if ((keys[i]<4 || keys[i]>6) && !book_unmove(&layout,&xs[i],&ys[i])) continue;
				xs[kept]=xs[i]; ys[kept]=ys[i]; keys[kept++]=keys[i];
			}
			n=kept;
		}
		uint64_t start = __atomic_load_n(&book_tap_state, __ATOMIC_RELAXED);
		if (start) {
			uint64_t frame = display_frames();
			if (!n && frame - (start>>4) < 5 && book_in_play(frame)) {
                int slot=(int)(start&15);
                static const int tx[]={1270,1415,1560,1705,1705,1560,1415,1270,1810,1550,1430,1565,1700};
                static const int ty[]={1000,1000,1000,1000,860,860,860,860,1000,995,992,992,992};
                ADD(7,tx[slot],ty[slot]);
            }
			else __atomic_compare_exchange_n(&book_tap_state, &start, 0, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
		}
	}
	#undef ADD
	if (n && port >= 0 && port < 2) last_touch_key[port] = keys[0];
	return n;
}
static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static int touchpad_active(void) { for (int i = 0; i < TP_FINGERS; i++) if (tp_down[i]) return 1; return 0; }
/* everything gamepad touch holds, let go: the menu opened, or the pad went away */
static void gamepad_touch_release(void) {
	book_heal_held = 0;
	book_bag_held = book_bag_modifier_consumed = 0;
	book_bag_consumed = 0;
	__atomic_store_n(&book_tap_state, 0, __ATOMIC_RELAXED);
	motion_pause();   /* (and the gyro: the next sample starts a fresh interval) */
	for (int i = 0; i < TP_FINGERS; i++) tp_down[i] = 0;
	cursor_lock = cur_down = 0; cur_mode = 0; lb_held = rb_held = 0; ltrig_on = rtrig_on = 0; ptrig[0] = ptrig[1] = 0;
	cur2_on = 0; cur_used_l = cur_used_r = 0; cur_cross = cur_trig[0] = cur_trig[1] = 0; trig_touch[0] = trig_touch[1] = 0;
	twist_pad = 0; twist_down = twist_drag;
	mouse_rear_down = 0;
	for (int i = 0; i < ST_FINGERS; i++) st_down[i] = 0;   /* (and the screen's fingers: the menu takes the screen) */
}
/* A touchscreen (SDL's direct touch devices: a laptop's or a handheld's screen; a trackpad's fingers stay the mouse, unless
 * RECOMP_TOUCH_ANY=1, which takes any touch device's, a Mac trackpad's included, as the screen's: a multi-touch test without a
 * touchscreen). Each finger is a contact of its own on the front panel where it lands on the picture (one on the bars touches
 * nothing), held as it moves (clamped to the picture's edge), the rear panel's instead when RB is held as it lands, as the
 * touchpad's are. Six at once, the front panel's own limit. */
static int touch_any(void) { static int v = -1; if (v < 0) v = getenv("RECOMP_TOUCH_ANY") != 0; return v; }
#define SCRIPT_TOUCH_ID ((SDL_TouchID)0x6e746976)   /* finger_script's device */
/* RECOMP_FINGER_SCRIPT="frame:down|move|up:finger:x,y;..." (x, y 0-1 across the window): those finger events pushed into SDL's
 * queue at those frames, a touchscreen of their own -- screen_finger's test without one (the windowed loop: a window is needed) */
static void finger_script(void) {
	static const char *p = (const char *)1; if (p == (const char *)1) p = getenv("RECOMP_FINGER_SCRIPT");
	extern uint64_t display_frames(void);
	while (p && *p) {
		unsigned long long f; char kind[8]; unsigned id; float x = 0, y = 0;
		const int n = sscanf(p, "%llu:%7[a-z]:%u:%f,%f", &f, kind, &id, &x, &y);
		if (n < 3) { p = 0; break; }
		if (display_frames() < f) break;
		SDL_Event ev; SDL_zero(ev);
		ev.type = !strcmp(kind, "down") ? SDL_EVENT_FINGER_DOWN : !strcmp(kind, "up") ? SDL_EVENT_FINGER_UP : SDL_EVENT_FINGER_MOTION;
		ev.tfinger.touchID = SCRIPT_TOUCH_ID; ev.tfinger.fingerID = (SDL_FingerID)id + 1; ev.tfinger.x = x; ev.tfinger.y = y; ev.tfinger.pressure = 1;
		SDL_PushEvent(&ev);
		fprintf(stderr, "    finger script: frame %llu: %s finger %u at %.3f,%.3f\n", (unsigned long long)display_frames(), kind, id, x, y);
		p = strchr(p, ';'); if (p) p++;
	}
}
static void screen_finger(const SDL_Event *e) {
	if (!touch_any() && e->tfinger.touchID != SCRIPT_TOUCH_ID && SDL_GetTouchDeviceType(e->tfinger.touchID) != SDL_TOUCH_DEVICE_DIRECT) return;
	int w = 0, h = 0; SDL_GetWindowSize(win, &w, &h);
	const float mx = e->tfinger.x * (float)w, my = e->tfinger.y * (float)h;   /* (SDL's finger positions: 0-1 across the window) */
	int k = -1, free_k = -1;
	for (int i = 0; i < ST_FINGERS; i++) { if (st_down[i] && st_id[i] == e->tfinger.fingerID) k = i; else if (!st_down[i] && free_k < 0) free_k = i; }
	if (e->type == SDL_EVENT_FINGER_UP || e->type == SDL_EVENT_FINGER_CANCELED) { if (k >= 0 && (e->type == SDL_EVENT_FINGER_CANCELED || hold_release(&hold_st[k]))) st_down[k] = 0; return; }
	int tx, ty;
	if (k < 0) {   /* a new finger (a motion of one that landed on the bars is ignored) */
		if (e->type != SDL_EVENT_FINGER_DOWN || free_k < 0 || !mouse_to_touch(mx, my, 0, &tx, &ty)) return;
		k = free_k; st_id[k] = e->tfinger.fingerID; st_port[k] = rb_held; hold_down(&hold_st[k]);
	} else if (!mouse_to_touch(mx, my, 1, &tx, &ty)) return;
	st_x[k] = tx; st_y[k] = st_port[k] ? clampi(ty, REAR_Y0, REAR_Y1) : ty;
	st_down[k] = 1;
}

int window_active(void) { return active; }

static SDL_GPUDevice *gpu;
void *window_gpu_device(void) { return gpu; }   /* for a future gfx_gpu.c */
void *window_handle(void) { return win; }

/* ---- audio: an SDL audio stream per Vita output port, bound to the default playback device.
 * Output queues the samples and blocks while more than a few buffers wait, so the game is paced
 * by the sound card as on the hardware */
static SDL_AudioStream *streams[8];
static uint32_t afreq[8], achan[8];
static int nstreams;
static volatile int sfree[8];   /* a released port's stream (audio_close), still bound to the device, for the next open */
static float av_audio_ms[8] = {10, 10, 10, 10, 10, 10, 10, 10};   /* the A/V sync's per-port terms (av_auto_delay) */
static int av_applied[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
int audio_open(uint32_t freq, uint32_t channels, uint32_t samples) {
	(void)samples;
	if (!active) return 0;
	if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) return 0;
	SDL_AudioSpec want = {SDL_AUDIO_S16, (int)channels, (int)freq};
	/* a released port's stream first: the new port's format, nothing queued, its A/V terms started over */
	for (int k = 0; k < nstreams; k++) if (sfree[k] && SDL_SetAudioStreamFormat(streams[k], &want, 0)) {
		SDL_ClearAudioStream(streams[k]);
		afreq[k] = freq; achan[k] = channels; av_audio_ms[k] = 10; av_applied[k] = -1;
		sfree[k] = 0;
		return k + 1;
	}
	if (nstreams >= 8) return 0;
	/* the device's own buffer, in sample frames (before the first stream opens it): small, so what the
	 * game hears as "played" is close to what the speakers play (RECOMP_AUDIO_FRAMES overrides) */
	if (!nstreams) SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, getenv("RECOMP_AUDIO_FRAMES") ? getenv("RECOMP_AUDIO_FRAMES") : "256");
	SDL_AudioStream *s = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &want, 0, 0);
	if (!s) return 0;
	SDL_ResumeAudioStreamDevice(s);
	streams[nstreams] = s; afreq[nstreams] = freq; achan[nstreams] = channels;
	return ++nstreams;   /* 1-based handle; 0 means "failed to open" to callers */
}
/* the port was released (sceAudioOutReleasePort): what it still held is dropped, and its stream waits for the next open */
void audio_close(int dev) {
	if (dev < 1 || dev > nstreams) return;
	SDL_ClearAudioStream(streams[dev - 1]);
	sfree[dev - 1] = 1;
}
static int av_extra_bytes(int k) { return av_applied[k] > 0 ? (int)((uint64_t)av_applied[k] * afreq[k] / 1000) * (int)achan[k] * 2 : 0; }
/* the bytes the game handed over that haven't played yet (sceAudioOutGetRestSample): the queue less the A/V delay this side
 * holds, which the game's own timing never sees (audio_output) */
int audio_rest_bytes(int dev) {
	if (dev < 1 || dev > nstreams || sfree[dev - 1]) return 0;
	int q = SDL_GetAudioStreamQueued(streams[dev - 1]) - av_extra_bytes(dev - 1);
	return q > 0 ? q : 0;
}
/* ---- automatic A/V sync: the audio held back so that sound and picture of one moment of game time come
 * out together, from measured terms (no per-game or per-frame-rate tuning):
 *   picture: the game's update -> its flip (about one flip interval, display.c) + the flip -> this
 *            window's submit (measured in the present loop) + the compositor and scan-out (1.5 display
 *            refreshes, the one estimated term)
 *   sound:   each port's own queue ahead of the new buffer + the device buffer (measured per buffer)
 * delay = picture - sound + a small bias toward late sound (people notice sound early ~3x sooner than
 * late; RECOMP_AV_BIAS_MS, default 10) + "audio_sync_trim_ms" (-100..100, settings.ini only, per game). Uncharted's cutscene dialogue ran ~47 ms ahead of the mouths with
 * none, and the right fixed value moved with the frame rate (2026-10-09). */
static volatile float av_video_ms = 25.0f;   /* flip -> submit + compositor, averaged (the present loop) */
int window_audio_auto_delay_ms(void) { return av_applied[0] < 0 ? 0 : av_applied[0]; }
static int av_auto_delay(int port) {
	extern float display_frame_period_ms(void);
	static float bias = -1; if (bias < 0) bias = getenv("RECOMP_AV_BIAS_MS") ? (float)atof(getenv("RECOMP_AV_BIAS_MS")) : 10.0f;
	float trim = (float)settings_int("audio_sync_trim_ms", 0);   /* settings.ini's fine-tune: the constant part no measurement covers (compositor, speakers, a game's pipeline depth) */
	float target = display_frame_period_ms() + av_video_ms - av_audio_ms[port] + bias + trim;
	if (target < 0) target = 0; if (target > 300) target = 300;
	static float last_trim[8] = {-1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f, -1e9f};
	int moved = trim != last_trim[port]; last_trim[port] = trim;   /* the fine-tune moved: apply it at once, whatever the size */
	if (moved || av_applied[port] < 0 || target - (float)av_applied[port] > 5 || (float)av_applied[port] - target > 5) av_applied[port] = (int)(target + 0.5f);   /* else 5 ms hysteresis: each change is a small skip */
	return av_applied[port];
}
void audio_output(int dev, const void *buf, uint32_t bytes) {
	if (dev < 1 || dev > nstreams || sfree[dev - 1]) return;
	SDL_AudioStream *s = streams[dev - 1];
	/* the overlay is open, or the menu bar's Game > Pause is on: the game is paused (display.c's vblank
	 * wait parks it; see that file's comment), but a buffer already queued before the pause would
	 * otherwise keep playing out -- drop this one and clear what's left so the pause is silent at
	 * once, not a fraction of a second late */
	if (overlay_game_paused()) {
		SDL_ClearAudioStream(s);
		/* and the game's audio thread waits the pause out with the rest of the game. Returned to at once, it ran its
		 * sound system flat out for as long as the menu stayed open -- every voice and stream played on to its end
		 * unheard (Killzone: three times real time over a session with menu visits; after them its streamed ambience
		 * and dialogue had run dry or out of step) */
		int b = sched_block_begin();
		while (overlay_game_paused()) SDL_Delay(5);
		if (b) sched_block_end();
		return;
	}
	/* metrics.c's audio stats: a port that already held less than one buffer's worth when this
	 * one arrives was about to run (or just ran) dry -- the best this path can tell about an
	 * underrun without deeper SDL hooks, counted cumulatively across the run */
	static uint32_t underruns;
	if (SDL_GetAudioStreamQueued(s) < (int)bytes) underruns++;
	/* the master volume (settings "volume" 0..1, the menu's slider; RECOMP_VOLUME wins): the port's
	 * gain, set when it changes */
	static float applied[8] = {-1, -1, -1, -1, -1, -1, -1, -1};
	float vol = getenv("RECOMP_VOLUME") ? (float)atof(getenv("RECOMP_VOLUME")) : (float)settings_float("volume", 1.0);
	if (vol < 0) vol = 0; if (vol > 1) vol = 1;
	if (vol != applied[dev - 1]) { SDL_SetAudioStreamGain(s, vol); applied[dev - 1] = vol; }
	/* the audio delay: av_auto_delay's measured A/V sync (plus settings.ini's "audio_sync_trim_ms" fine-tune),
	 * that much audio held in the port's queue beyond the pacing depth, so everything the game hands over
	 * reaches the speakers that much later while the game's own timing (the buffers it has handed over)
	 * is unchanged. The queue is topped up with silence when it holds less (the delay rose, or the port
	 * ran dry); a lower delay drains through the pacing wait below. (A fixed delay, settings
	 * "audio_delay_ms" / RECOMP_AUDIO_DELAY_MS, was removed 2026-10-15: the dialogue running ahead of the
	 * lips it was set to hide was NGS reporting a stereo voice's samples at half the hardware's count --
	 * ngs.c h_voice_state -- and a fixed number went stale with every fix.) */
	int extra = 0;
	{	int frame = (int)achan[dev - 1] * 2, q = SDL_GetAudioStreamQueued(s);
		static int dev_frames = -1; if (dev_frames < 0) dev_frames = getenv("RECOMP_AUDIO_FRAMES") ? atoi(getenv("RECOMP_AUDIO_FRAMES")) : 256;
		{	/* this port's own latency for the new buffer, our delay excluded (av_auto_delay) */
			float bpms = (float)afreq[dev - 1] / 1000.0f * (float)frame, held = av_applied[dev - 1] > 0 ? (float)av_applied[dev - 1] * bpms : 0;
			float lat = ((float)q - held) / bpms; if (lat < 0) lat = 0;
			lat += (float)dev_frames * 1000.0f / (float)afreq[dev - 1];
			av_audio_ms[dev - 1] += (lat - av_audio_ms[dev - 1]) * 0.05f;
		}
		int dms = av_auto_delay(dev - 1);
		extra = (int)((uint64_t)dms * afreq[dev - 1] / 1000) * frame;
		if (extra && q < extra) { static uint8_t zero[8192]; for (int pad = (extra - q) / frame * frame; pad > 0;) { int n = pad < (int)sizeof zero ? pad : (int)sizeof zero; SDL_PutAudioStreamData(s, zero, n); pad -= n; } }
	}
	SDL_PutAudioStreamData(s, buf, (int)bytes);
	{	uint32_t ms = 0;
		for (int i = 0; i < nstreams; i++) { int q = SDL_GetAudioStreamQueued(streams[i]); uint32_t bps = achan[i] * 2 * (afreq[i] / 1000); if (bps) ms += (uint32_t)q / bps; }
		metrics_set_audio(ms, (uint32_t)nstreams, underruns);
	}
	/* pacing: the call returns once at most `depth` buffers wait behind the one playing -- the Vita's
	 * output is double-buffered (one pending), and a game times its cutscenes by the buffers it has
	 * handed over. Three (until 2026-10-09) put Uncharted's dialogue port (1024-sample buffers) up to
	 * ~85 ms behind the lips. settings "audio_buffers" 1..4 (default 1; RECOMP_AUDIO_QUEUE wins): more if
	 * a slow machine crackles. The pacing sleep gives the guest thread's run slot up (RECOMP_SCHED). */
	static int depth = -1;
	if (depth < 0) { depth = getenv("RECOMP_AUDIO_QUEUE") ? atoi(getenv("RECOMP_AUDIO_QUEUE")) : settings_int("audio_buffers", 1); if (depth < 1) depth = 1; if (depth > 4) depth = 4; }
	if (SDL_GetAudioStreamQueued(s) > depth * (int)bytes + extra) {
		int b = sched_block_begin();
		while (SDL_GetAudioStreamQueued(s) > depth * (int)bytes + extra) SDL_Delay(1);
		if (b) sched_block_end();
	}
}

/* frame generation (runtime/gfx/framegen): a game drawing fewer frames than the display refreshes has each frame shown
 * for n refreshes; all but the last of them show frames made between it and the one before (t = 1/n, 2/n, ...), so the
 * motion steps every refresh. n: the median of the last 8 gaps between new frames, in refreshes (2 for a 30 fps game on
 * 60 Hz, 4 on 120 Hz; 1, nothing to make, at the display's own rate). The made frames come first, so the picture is
 * (n-1)/n of a game frame later than without: the price of the smoothness. A late game frame: the newest stays up. */
static int fg_late;   /* refreshes a new game frame waits behind the made ones (the A/V sync's picture term counts them) */
extern void gfx_gpu_frame_gen_vectors(int on);
/* mv, mw x mh: the game's motion for src when it is fresh (the renderer's motion pass, window_frame_vectors), or 0 */
static SDL_GPUTexture *frame_gen(SDL_GPUCommandBuffer *cmd, SDL_GPUTexture *src, uint32_t w, uint32_t h, uint32_t levels, int fresh, SDL_GPUTexture *mv, uint32_t mw, uint32_t mh) {
	static int on, since, gaps[8], ngap, phase, n = 1;
	static int log = -1; static unsigned made, frames, moved; static uint64_t t_log;   /* counted each second (RECOMP_FRAME_GEN_LOG=1 logs them) */
	if (log < 0) log = getenv("RECOMP_FRAME_GEN_LOG") != 0;
	if (!fg_wanted()) { if (on) { fg_forget(); on = 0; metrics_set_frame_gen(0); gfx_gpu_frame_gen_vectors(0); } fg_late = 0; return src; }
	if (!on) { fg_forget(); on = 1; ngap = 0; since = 0; phase = 0; n = 1; }
	gfx_gpu_frame_gen_vectors(fg_game_motion());   /* (the renderer's motion pass runs while frame generation takes its vectors) */
	since++;
	if (fresh) {
		gaps[ngap++ % 8] = since; since = 0;
		int k = ngap < 8 ? ngap : 8, s[8];
		memcpy(s, gaps, sizeof s);
		for (int i = 1; i < k; i++) for (int j = i; j > 0 && s[j - 1] > s[j]; j--) { int x = s[j]; s[j] = s[j - 1]; s[j - 1] = x; }
		n = s[k / 2]; if (n < 1) n = 1; if (n > 4) n = 4;
		fg_vectors(fg_game_motion() ? mv : 0, mw, mh, 0); if (mv && fg_game_motion()) moved++;
		fg_frame(gpu, cmd, src, w, h, levels);
		phase = 0; frames++;
	}
	fg_late = n >= 2 ? n - 1 : 0;
	if (now_us() - t_log > 1000000) {   /* each second: the frames shown, for the fps counters (metrics.c), and RECOMP_FRAME_GEN_LOG=1's cadence */
		metrics_set_frame_gen(made ? frames + made : 0);
		if (log) fprintf(stderr, "    framegen: every game frame shown for %d refreshes, %u game frames (%u with the game's motion) and %u made in the last second\n", n, frames, moved, made);
		made = frames = moved = 0; t_log = now_us();
	}
	if (n < 2 || phase >= n - 1) return src;
	SDL_GPUTexture *g = fg_make(gpu, cmd, (float)(phase + 1) / (float)n);
	phase++;
	if (g) made++;
	return g ? g : src;
}

/* the GPU backend's frame: blitted (on the game thread) into one of three RGBA8 textures here, the
 * present loop shows the latest; three so the one being written is never the one being shown */
static SDL_GPUTexture *gtex[3]; static uint32_t gtw[3], gth[3]; static int gidx = -1, gshow = -1, gnew;
static uint32_t gtl[3];   /* each one's mip levels (window_present_gpu: more than one when it is over twice the window's size) */
/* each slot's motion for frame generation (gfx_gpu.c's fgv_snapshot, through window_frame_vectors): the renderer's RG16F
 * vectors, gmw x gmh of them covering the frame; ghv 0: none came with it */
static SDL_GPUTexture *gmv[3]; static uint32_t gmvw[3], gmvh[3], gmw[3], gmh[3]; static int ghv[3];
static SDL_GPUTexture *pend_mv; static uint32_t pend_w, pend_h, pend_rw, pend_rh;   /* window_frame_vectors' for the next window_present_gpu (the same thread) */
void window_frame_vectors(void *mv, uint32_t w, uint32_t h, uint32_t rw, uint32_t rh) { pend_mv = mv; pend_w = w; pend_h = h; pend_rw = rw; pend_rh = rh; }
void window_pixel_size(uint32_t *w, uint32_t *h) { *w = win_pw; *h = win_ph; }
static uint64_t gready_us[3];   /* when each was handed over (the game's flip, as the GPU backend presents it): RECOMP_LATENCY_LOG */
static int frames_in_flight = 2;
/* the overlay needs real pixels to blend against, and the GPU-rendered path's frame never otherwise
 * touches the CPU; these two transfer buffers (one each direction -- SDL_GPU's usage hint may pick
 * different memory for them, so one buffer doesn't stand in for both) round-trip it through the
 * composite only while the overlay is actually on. ensure_osd_rt resizes both together. */
static SDL_GPUTransferBuffer *osd_dl, *osd_ul; static uint32_t osd_rtw, osd_rth;
static int ensure_osd_rt(uint32_t w, uint32_t h) {
	if (osd_dl && osd_rtw == w && osd_rth == h) return 1;
	if (osd_dl) SDL_ReleaseGPUTransferBuffer(gpu, osd_dl);
	if (osd_ul) SDL_ReleaseGPUTransferBuffer(gpu, osd_ul);
	SDL_GPUTransferBufferCreateInfo dci = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 4 * w * h };
	SDL_GPUTransferBufferCreateInfo uci = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 4 * w * h };
	osd_dl = SDL_CreateGPUTransferBuffer(gpu, &dci); osd_ul = SDL_CreateGPUTransferBuffer(gpu, &uci);
	osd_rtw = w; osd_rth = h;
	return osd_dl && osd_ul;
}
/* the overlay onto a GPU-rendered frame: download `src`, composite on the CPU, upload into `dst`
 * (1 done, 0 if any step failed: the caller blits the plain frame instead) */
static int osd_round_trip(SDL_GPUTexture *src, SDL_GPUTexture *dst, uint32_t w, uint32_t h) {
	SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(gpu);
	if (!cmd) return 0;
	SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
	SDL_GPUTextureRegion sr = { .texture = src, .w = w, .h = h, .d = 1 };
	SDL_GPUTextureTransferInfo dt = { .transfer_buffer = osd_dl, .pixels_per_row = w, .rows_per_layer = h };
	SDL_DownloadFromGPUTexture(cp, &sr, &dt);
	SDL_EndGPUCopyPass(cp);
	SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
	if (fence) { SDL_WaitForGPUFences(gpu, true, &fence, 1); SDL_ReleaseGPUFence(gpu, fence); }
	void *dl = SDL_MapGPUTransferBuffer(gpu, osd_dl, false);
	void *ul = dl ? SDL_MapGPUTransferBuffer(gpu, osd_ul, true) : 0;
	if (ul) { memcpy(ul, dl, 4u * w * h); metrics_osd_composite((uint8_t *)ul, w, w, h); SDL_UnmapGPUTransferBuffer(gpu, osd_ul); }
	if (dl) SDL_UnmapGPUTransferBuffer(gpu, osd_dl);
	SDL_GPUCommandBuffer *cmd2 = ul ? SDL_AcquireGPUCommandBuffer(gpu) : 0;
	if (!cmd2) return 0;
	SDL_GPUCopyPass *up = SDL_BeginGPUCopyPass(cmd2);
	SDL_GPUTextureTransferInfo si = { .transfer_buffer = osd_ul, .pixels_per_row = w, .rows_per_layer = h };
	SDL_GPUTextureRegion dr = { .texture = dst, .w = w, .h = h, .d = 1 };
	SDL_UploadToGPUTexture(up, &si, &dr, true);
	SDL_EndGPUCopyPass(up);
	SDL_SubmitGPUCommandBuffer(cmd2);
	return 1;
}
static int osd_cpu(void) { static int v = -1; if (v < 0) v = getenv("RECOMP_OSD_CPU") != 0; return v; }   /* RECOMP_OSD_CPU=1: the overlay composited into the frame's pixels on the CPU, as before the ImGui HUD */
void window_present_gpu(void *src, uint32_t w, uint32_t h, int raw) {
	if (!active || !gpu || !w || !h || w > 16384 || h > 16384) return;
	#ifdef __APPLE__
    /* The swapchain limits window submissions only. Bound the game producer
     * separately so Metal cannot accumulate seconds of supersampled frames.
     * Never hold the window mutex while waiting for the GPU. */
    static SDL_GPUFence *submitted[2];
    static unsigned slot;
    int paced = __atomic_load_n(&book_pacing, __ATOMIC_RELAXED);
    if (paced && submitted[slot]) {
        uint64_t start = now_us();
        SDL_WaitForGPUFences(gpu, true, &submitted[slot], 1);
        SDL_ReleaseGPUFence(gpu, submitted[slot]);
        submitted[slot] = NULL;
        if (now_us() - start > 4000) __atomic_store_n(&producer_late, 1, __ATOMIC_RELAXED);
    }
#endif
    pthread_mutex_lock(&lock);
    int n = (gidx + 1) % 3; if (n == gshow) n = (n + 1) % 3;
	/* a frame over twice the window's size (render scale 4x and up on most displays) carries mip levels,
	 * so the present loop can blit from the level just above the window's size: a linear blit across a
	 * bigger ratio samples only some of the pixels -- the extra resolution came out as shimmer instead of
	 * supersampling */
	uint32_t levels = 1;
	if (win_pw && win_ph) while (levels < 6 && (w >> levels) >= win_pw && (h >> levels) >= win_ph) levels++;
	if (gtex[n] && (gtw[n] != w || gth[n] != h || gtl[n] != levels)) { SDL_ReleaseGPUTexture(gpu, gtex[n]); gtex[n] = 0; }
	if (!gtex[n]) {
		SDL_GPUTextureCreateInfo ci = { .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
			.width = w, .height = h, .layer_count_or_depth = 1, .num_levels = levels, .sample_count = SDL_GPU_SAMPLECOUNT_1 };
		gtex[n] = SDL_CreateGPUTexture(gpu, &ci); gtw[n] = w; gth[n] = h; gtl[n] = levels;
	}
	/* the overlay is off here by default (RECOMP_OSD=0, metrics.c's own comment says why): without
	 * a blending shader of its own in gfx_gpu.c (not written yet), the only way to blend a
	 * translucent overlay onto a frame that's already a GPU texture is to round-trip it through the
	 * CPU -- download `src`, composite, re-upload into gtex[n] below -- with a GPU fence wait to
	 * make the download safe to read. That's a real per-frame stall, only worth paying when someone
	 * actually asked to see the overlay (F1 or RECOMP_OSD=1|2); otherwise this falls through to the
	 * plain same-GPU blit at the bottom, unchanged from before this feature existed. */
	/* ... which is why, with the ImGui overlay up (overlay_draws_hud: every windowed run), the lines are
	 * now drawn by ImGui into the swapchain in the present loop below, beside the touch markers
	 * (overlay_marks), and this round trip isn't taken: the overlay on, the frame no longer costs a GPU
	 * sync. Our test setup had osd=2 on at render scale 2: 8 MB down, 8 MB up and the frame's whole
	 * GPU time waited for, every frame. RECOMP_OSD_CPU=1: the composite below, as before. */
	int osd = gtex[n] && metrics_osd_level() > 0 && !(overlay_draws_hud() && !osd_cpu()) && ensure_osd_rt(w, h);
	if (osd) {
		/* the round trip waits on the GPU: not under the lock the present loop takes every
		 * iteration. Only this thread (gfx_gpu_present, under the renderer's lock) uses the
		 * transfer buffers, and slot n can't be shown until it's published below. */
		SDL_GPUTexture *dst = gtex[n];
		pthread_mutex_unlock(&lock);
		int done = osd_round_trip(src, dst, w, h);
		pthread_mutex_lock(&lock);
		if (done) { gidx = n; gnew = 1; new_frame = 0; gready_us[n] = now_us(); ghv[n] = 0; pend_mv = 0; } else osd = 0;
	}
	if (!osd) {
		SDL_GPUCommandBuffer *cmd = gtex[n] ? SDL_AcquireGPUCommandBuffer(gpu) : 0;
		if (cmd && raw) {
			/* raw: an sRGB frame (Killzone's). A blit would decode it on the way into this plain texture; a copy moves
			 * the bytes as they are, which is what the display scans out. Metal copies only between identical formats:
			 * there post.c's pass reads the frame and encodes it back (byte for byte) */
			extern int post_srgb_raw(SDL_GPUDevice *, SDL_GPUCommandBuffer *, SDL_GPUTexture *, SDL_GPUTexture *, uint32_t, uint32_t);
			const char *dv = SDL_GetGPUDeviceDriver(gpu);
			if (!(dv && !strcmp(dv, "vulkan")) && post_srgb_raw(gpu, cmd, src, gtex[n], w, h)) {}
			else {
				SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
				SDL_GPUTextureLocation s = { .texture = src }, d = { .texture = gtex[n] };
				SDL_CopyGPUTextureToTexture(cp, &s, &d, w, h, 1, false);
				SDL_EndGPUCopyPass(cp);
			}
		} else if (cmd) {
			SDL_GPUBlitInfo blit = { .source = { .texture = src, .w = w, .h = h }, .destination = { .texture = gtex[n], .w = w, .h = h }, .load_op = SDL_GPU_LOADOP_DONT_CARE, .filter = SDL_GPU_FILTER_NEAREST };
			SDL_BlitGPUTexture(cmd, &blit);
		}
		ghv[n] = 0;
		if (cmd && pend_mv) {   /* the frame's motion beside it (frame_gen) */
			if (gmv[n] && (gmvw[n] != pend_w || gmvh[n] != pend_h)) { SDL_ReleaseGPUTexture(gpu, gmv[n]); gmv[n] = 0; }
			if (!gmv[n]) {
				SDL_GPUTextureCreateInfo mci = { .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT, .usage = SDL_GPU_TEXTUREUSAGE_SAMPLER,
					.width = pend_w, .height = pend_h, .layer_count_or_depth = 1, .num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1 };
				gmv[n] = SDL_CreateGPUTexture(gpu, &mci); gmvw[n] = pend_w; gmvh[n] = pend_h;
			}
			if (gmv[n]) {
				SDL_GPUCopyPass *mcp = SDL_BeginGPUCopyPass(cmd);
				SDL_GPUTextureLocation ms = { .texture = (SDL_GPUTexture *)pend_mv }, md = { .texture = gmv[n] };
				SDL_CopyGPUTextureToTexture(mcp, &ms, &md, pend_w, pend_h, 1, false);
				SDL_EndGPUCopyPass(mcp);
				ghv[n] = 1; gmw[n] = pend_rw; gmh[n] = pend_rh;
			}
		}
		pend_mv = 0;
		if (cmd) {
			if (gtl[n] > 1) SDL_GenerateMipmapsForGPUTexture(cmd, gtex[n]);
			#ifdef __APPLE__
            if (paced) {
                submitted[slot] = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
                slot ^= 1;
            } else
#endif
            SDL_SubmitGPUCommandBuffer(cmd);
            gidx = n; gnew = 1; new_frame = 0; gready_us[n] = now_us();
		}
	}
	pthread_mutex_unlock(&lock);
}
/* RECOMP_OVERLAY_DUMP=path.ppm (a verification aid, no window needed): the first time this frame
 * passes through here, render the in-game menu once, forced open, over a copy of it, and write the
 * result -- then let the run carry on exactly as before. It calls overlay_render_forced, never
 * overlay_open/overlay_is_open, so nothing else that keys off the overlay being open (display.c's
 * pause gate, this file's own input routing and audio mute above) is ever affected by it; a run with
 * this unset pays one cached getenv and a branch, same as metrics.c's RECOMP_OSD_DUMP. Works with
 * either graphics backend: by the time window_present is called, RECOMP_GFX=gpu has already synced
 * its rendered frame into this same guest memory (gfx_gpu.c's present, for exactly this reason). */
static void overlay_dump_maybe(uint32_t base, uint32_t w, uint32_t h, uint32_t pitch) {
	static int done = -1;
	if (done < 0) { const char *e = getenv("RECOMP_OVERLAY_DUMP"); done = e ? 0 : 1; }
	if (done) return;
	/* vitarecomp test sets RECOMP_SHOT_LAST to the frame it's capturing (TEST_FRAMES) and exits the
	 * process right after writing that shot -- one window_present call later than this one, which as
	 * a result never happens (gfx_soft.c's gfx_soft_present calls shot() then checks that exit
	 * before it ever reaches window_present). Wait for the LAST window_present call the run will
	 * ever make instead: display_frames() reaches RECOMP_SHOT_LAST exactly once, on the call right
	 * before that exit -- as close to the shot frame as this hook can structurally get, and the same
	 * scene. Standalone (no RECOMP_SHOT_LAST), fire on the first frame there is. */
	extern uint64_t display_frames(void);
	static long target = -2; if (target == -2) { const char *e = getenv("RECOMP_SHOT_LAST"); target = e ? atol(e) : -1; }
	if (target >= 0 && (long)display_frames() != target) return;
	done = 1;
	const char *path = getenv("RECOMP_OVERLAY_DUMP");
	if (!gpu) { fprintf(stderr, "RECOMP_OVERLAY_DUMP: no GPU device, skipping\n"); return; }
	if (!overlay_init(gpu, 0, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM)) { fprintf(stderr, "RECOMP_OVERLAY_DUMP: overlay_init failed\n"); return; }
	uint8_t *tmp = malloc(4u * w * h);
	if (!tmp) return;
	for (uint32_t y = 0; y < h; y++) memcpy(tmp + 4u * w * y, G(base + 4 * pitch * y), 4u * w);
	SDL_GPUTextureCreateInfo ci = { .type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET,
		.width = w, .height = h, .layer_count_or_depth = 1, .num_levels = 1, .sample_count = SDL_GPU_SAMPLECOUNT_1 };
	SDL_GPUTexture *tex = SDL_CreateGPUTexture(gpu, &ci);
	SDL_GPUTransferBufferCreateInfo uci = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 4u * w * h };
	SDL_GPUTransferBuffer *up = SDL_CreateGPUTransferBuffer(gpu, &uci);
	SDL_GPUTransferBufferCreateInfo dci = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD, .size = 4u * w * h };
	SDL_GPUTransferBuffer *down = SDL_CreateGPUTransferBuffer(gpu, &dci);
	if (!tex || !up || !down) {
		fprintf(stderr, "RECOMP_OVERLAY_DUMP: out of GPU memory\n"); free(tmp);
		if (tex) SDL_ReleaseGPUTexture(gpu, tex);
		if (up) SDL_ReleaseGPUTransferBuffer(gpu, up);
		if (down) SDL_ReleaseGPUTransferBuffer(gpu, down);
		return;
	}
	/* RECOMP_OVERLAY_DUMP_UI: what to show (overlay.h's overlay_render_forced; default the full menu), one
	 * dump per comma-separated entry, each over a fresh copy of the same frame, named f_<entry>.ppm when
	 * there are several */
	char uis[256]; snprintf(uis, sizeof uis, "%s", getenv("RECOMP_OVERLAY_DUMP_UI") ? getenv("RECOMP_OVERLAY_DUMP_UI") : "menu");
	int several = strchr(uis, ',') != 0;
	for (char *ui = strtok(uis, ","); ui; ui = strtok(0, ",")) {
		void *dst = SDL_MapGPUTransferBuffer(gpu, up, true);
		if (dst) { memcpy(dst, tmp, 4u * w * h); SDL_UnmapGPUTransferBuffer(gpu, up); }
		/* three command buffers in order: the frame's upload; the overlay's own (overlay_render_forced
		 * submits one per frame it draws -- the ImGui backend's buffers are per frame; the closed-state
		 * modes draw the HUD, RECOMP_OSD's lines, under the bar in that same frame, as the live path does);
		 * the download. The device runs them in submission order. */
		SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(gpu);
		SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
		SDL_GPUTextureTransferInfo si = { .transfer_buffer = up, .pixels_per_row = w, .rows_per_layer = h };
		SDL_GPUTextureRegion dr = { .texture = tex, .w = w, .h = h, .d = 1 };
		SDL_UploadToGPUTexture(cp, &si, &dr, true);
		SDL_EndGPUCopyPass(cp);
		SDL_SubmitGPUCommandBuffer(cmd);
		overlay_render_forced(gpu, tex, w, h, ui);   /* draws over the uploaded frame: LOAD, not CLEAR */
		cmd = SDL_AcquireGPUCommandBuffer(gpu);
		SDL_GPUCopyPass *cp2 = SDL_BeginGPUCopyPass(cmd);
		SDL_GPUTextureRegion sr = { .texture = tex, .w = w, .h = h, .d = 1 };
		SDL_GPUTextureTransferInfo dt = { .transfer_buffer = down, .pixels_per_row = w, .rows_per_layer = h };
		SDL_DownloadFromGPUTexture(cp2, &sr, &dt);
		SDL_EndGPUCopyPass(cp2);
		SDL_GPUFence *fence = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd);
		if (fence) { SDL_WaitForGPUFences(gpu, true, &fence, 1); SDL_ReleaseGPUFence(gpu, fence); }
		char out[600]; const char *dot = strrchr(path, '.');
		if (several) snprintf(out, sizeof out, "%.*s_%s%s", (int)(dot ? dot - path : (long)strlen(path)), path, ui, dot ? dot : "");
		else snprintf(out, sizeof out, "%s", path);
		const uint8_t *px = SDL_MapGPUTransferBuffer(gpu, down, false);
		FILE *f = px ? fopen(out, "wb") : 0;
		if (f) {
			fprintf(f, "P6\n%u %u\n255\n", w, h);
			for (uint32_t i = 0; i < w * h; i++) fwrite(px + 4 * i, 1, 3, f);
			fclose(f);
			fprintf(stderr, "    overlay: wrote the %ux%u dump (%s) to %s\n", w, h, ui, out);
		} else fprintf(stderr, "RECOMP_OVERLAY_DUMP: cannot write %s (%s)\n", out, SDL_GetError());
		if (px) SDL_UnmapGPUTransferBuffer(gpu, down);
	}
	free(tmp);
	SDL_ReleaseGPUTransferBuffer(gpu, down); SDL_ReleaseGPUTransferBuffer(gpu, up); SDL_ReleaseGPUTexture(gpu, tex);
}
void window_present(uint32_t base, uint32_t w, uint32_t h, uint32_t pitch) {
	if (!w || !h || w > 4096 || h > 4096) return;
	overlay_dump_maybe(base, w, h, pitch);
	if (!active) return;
	pthread_mutex_lock(&lock);
	gnew = 0; gshow = -1;   /* a software frame supersedes any GPU one */
	if (!frame || fw != w || fh != h) { free(frame); frame = malloc(4 * w * h); fw = w; fh = h; }
	for (uint32_t y = 0; y < h; y++) memcpy(frame + 4 * w * y, G(base + 4 * pitch * y), 4 * w);
	new_frame = 1;
	pthread_mutex_unlock(&lock);
}

static int book_camera_on(void);
static int book_lock;
static uint64_t combat_frame;
static int book_combat_active(void) {
    uint64_t seen = __atomic_load_n(&combat_frame, __ATOMIC_RELAXED);
    return seen && display_frames()-seen <= 4 && !overlay_is_open() && !overlay_dialog_active();
}
static int orbit_angle;
int window_book_r3_state(void) {
    return __atomic_load_n(&book_lock, __ATOMIC_RELAXED);
}
void window_book_release_target(void) {
    __atomic_store_n(&book_lock, 0, __ATOMIC_RELAXED);
}
void window_book_set_orbit(float angle) {
    if (isfinite(angle))
        __atomic_store_n(&orbit_angle, (int)(remainderf(angle,6.2831853f)*100000.f), __ATOMIC_RELAXED);
}
void window_book_combat(uint32_t player, int locked) {
    static uint32_t last_player;
    static unsigned misses;
    if (last_player != player) window_book_release_target();
    last_player = player;
    __atomic_store_n(&combat_frame, display_frames(), __ATOMIC_RELAXED);
    int state = window_book_r3_state();
    if (!state) misses = 0;
    else if (state == BOOK_RELEASE_FOR_NEXT) {
        if (!locked) {
            misses = 0;
            __atomic_compare_exchange_n(&book_lock,&state,BOOK_NEXT,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
        } else if (++misses > 15) {
            misses = 0;
            window_book_release_target();
        }
    } else if (locked) {
        misses = 0;
        int pending = state;
        __atomic_compare_exchange_n(&book_lock,&pending,BOOK_LOCKED,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
    } else if (state == BOOK_LOCKED || ++misses > 15) {
        misses = 0;
        window_book_release_target();
    }
}
static void book_orbit_input(uint8_t s[4]) {
    /* Map horizontal input onto the tangent and vertical onto the radius.
     * Let the game's own L action handle facing, attacks and collisions. */
    float a = __atomic_load_n(&orbit_angle,__ATOMIC_RELAXED) / 100000.f;
    float x = s[0]-128, y = s[1]-128, sn = sinf(a), cs = cosf(a);
    /* Rotate outside the per-axis dead zone. Otherwise a shallow turn
     * loses the smaller component and walks away from the target. */
    const float dead = 24.f;
    x = copysignf(fmaxf(0, fabsf(x)-dead), x);
    y = copysignf(fmaxf(0, fabsf(y)-dead), y);
    float scale = (127.f-dead) / fmaxf(127.f-dead,hypotf(x,y));
    float u = (x*cs-y*sn)*scale, v = (x*sn+y*cs)*scale;
    s[0] = (uint8_t)(128 + (fabsf(u)<.5f ? 0 : lroundf(u+copysignf(dead,u))));
    s[1] = (uint8_t)(128 + (fabsf(v)<.5f ? 0 : lroundf(v+copysignf(dead,v))));
}
/* Publish a single camera snapshot. The projection can change with aspect ratio. */
static float fade_distance, fade_plane[2];
float window_book_fade(float plane[2]) {
    if (!book_camera_recent(display_frames())) return 0;
    pthread_mutex_lock(&target_mutex);
    float distance = fade_distance;
    memcpy(plane, fade_plane, sizeof fade_plane);
    pthread_mutex_unlock(&target_mutex);
    return distance;
}
void window_book_set_fade(float distance, float height, float pitch) {
    pthread_mutex_lock(&target_mutex);
    fade_distance = 0;
    if (distance > 1 && height > .25f && projection_y > 0) {
        /* Reciprocal depth of the plane just above the player's feet,
         * as a linear function of screen Y in [-1,1] (positive down). */
        float h = height - .25f;
        fade_plane[0] = sinf(pitch) / h;
        fade_plane[1] = cosf(pitch) / (projection_y * h);
        fade_distance = distance;
    }
    pthread_mutex_unlock(&target_mutex);
}

void window_input(uint32_t *b, uint8_t s[4]) {
    *b = buttons & ~(L3 | R3 | PAD_L2 | PAD_R2);
    int r3 = window_book_r3_state();
    if (r3) {
        if (!book_combat_active() || cur_mode || !settings_int("book_r3_lock", 0)) { window_book_release_target(); r3 = 0; }
        else if (r3 != BOOK_RELEASE_FOR_NEXT) *b |= LTRIG;
    }
	for (int i = 0; i < 4; i++) s[i] = sticks[i];
	if (r3) {
        s[2] = s[3] = 128; /* no native right-stick retarget while latched */
        if (r3 == BOOK_LOCKED) book_orbit_input(s);
    }
    /* the sticks are the touch cursor while a bumper is held -- unless the touchpad is doing the touching
	 * (RB held only to put its fingers on the rear panel: the sticks stay the game's) */
	if (cur_mode && !touchpad_active()) {
		if (!cursor_lock) s[0] = s[1] = 128;
		s[2] = s[3] = 128;
	}
	if (book_controls() && book_camera_on()) s[2] = s[3] = 128; /* reserve look for the camera, not character facing */
	if (gesture_wanted()) s[2] = s[3] = 128;   /* a gesture window: the right stick flicks a swipe (window_touch_gesture_hint) */
	if (twist_wanted() && !kbm_on) s[0] = s[1] = s[2] = s[3] = 128;   /* a twist: the sticks are its fingers (window_touch_twist_hint) */
	if (tilt_section && (kbm_on || !pad_gyro)) s[0] = 128;   /* a tilt section: left/right is the tilt (A / D, a gyro-less pad's stick), not a step or a steer */
}
/* Book of Memories. The SDL event thread owns the keyboard state.
 * The game thread consumes the camera input once per view update. */
static int book_camera_toggle, book_camera_keys, book_reset_pending;
static int book_camera_on(void) {
	const char *option = getenv("SH_THIRD_PERSON");
	return (option && !strcmp(option, "1")) ^ __atomic_load_n(&book_camera_toggle, __ATOMIC_RELAXED);
}
static void book_switch_camera(void) {
	__atomic_store_n(&book_reset_pending, 0, __ATOMIC_RELAXED);
	__atomic_fetch_xor(&book_camera_toggle, 1, __ATOMIC_RELAXED);
	overlay_toast_titled("Camera", book_camera_on() ? "Third person (experimental)" : "Original", 2.0);
}
int window_book_third_person(void) { return book_camera_on(); }
void window_book_toggle_view(void) { book_switch_camera(); }
float window_book_distance(void) {
    float d = (float)settings_float("book_camera_distance", 9.0);
    return d >= 5.5f && d <= 14.f ? d : 9.f;
}
static void book_look_key(SDL_Keycode k, SDL_Scancode scan, int down, int repeat) {
    int bit = k == SDLK_J ? 1 : k == SDLK_L ? 2 : k == SDLK_I ? 4 : k == SDLK_K ? 8 : k == SDLK_HOME ? 16 : 0;
    if (!bit) bit = scan == SDL_SCANCODE_J ? 1 : scan == SDL_SCANCODE_L ? 2 :
                    scan == SDL_SCANCODE_I ? 4 : scan == SDL_SCANCODE_K ? 8 : 0;
    if (!bit) return;
    if (!down) __atomic_fetch_and(&book_camera_keys, ~bit, __ATOMIC_RELAXED);
    else if (!repeat && window_key_action(k) < 0 && !overlay_is_open() && !overlay_dialog_active())
        __atomic_fetch_or(&book_camera_keys, bit, __ATOMIC_RELAXED);
}
float window_book_stick_sensitivity(void) {
	float value = (float)settings_float("book_camera_stick_sensitivity", 1.0);
	return value >= 0.1f && value <= 5.f ? value : 1.f;
}
int window_book_camera(float *dx, float *dy, float *ax, float *ay, int *reset) {
	__atomic_store_n(&book_view_frame, display_frames(), __ATOMIC_RELAXED);
	if (!book_camera_on()) return 0;
	int keys = __atomic_load_n(&book_camera_keys, __ATOMIC_RELAXED);
	*reset = (keys & 16) | __atomic_exchange_n(&book_reset_pending, 0, __ATOMIC_RELAXED);
	*ax = *ay = *dx = *dy = 0;
	window_mouse_delta(dx, dy);
	if (cur_mode || touch_down || mouse_rear_down || gesture_wanted() || twist_wanted() ||
	    overlay_is_open() || overlay_dialog_active()) { *dx = *dy = 0; return 1; }
	*dx *= window_mouse_sens();
	*dy *= window_mouse_sens() * (window_mouse_invert() ? -1 : 1);
	{
        int axes = __atomic_load_n(&book_look_axes, __ATOMIC_RELAXED);
        float x = ((axes & 255) - 128) / 127.f, y = ((axes >> 8) - 128) / 127.f;
		float mag = sqrtf(x*x + y*y);
		if (mag > 0.18f) {
			float gain = fminf(1, (mag - 0.18f) / 0.82f) / mag;
			gain *= window_book_stick_sensitivity();
			*ax = x * gain;
			*ay = y * gain * (settings_int("book_invert_y", 0) ? -1.f : 1.f);
		}
	}
	if (keys & 3) *ax = !!(keys & 2) - !!(keys & 1);
	if (keys & 12) *ay = !!(keys & 8) - !!(keys & 4);
	return 1;
}

/* a PS TV's pad (display.c: the "2" reads of port 1): the handheld's L and R are its L1 and R1, as a PS TV gives them to a
 * game that never asks; the other shoulder pair is its L2 and R2, and the stick clicks are there */
void window_input_pad2(uint32_t *b, uint8_t s[4]) {
	const uint32_t v = buttons;
	window_input(b, s);
	*b = (*b & ~(LTRIG | RTRIG)) | (v & LTRIG ? L1 : 0) | (v & RTRIG ? R1 : 0) | (v & PAD_L2 ? LTRIG : 0) | (v & PAD_R2 ? RTRIG : 0) | (v & (L3 | R3));
}

/* the Vita input an action presses (L and R, and L2 and R2, are the shoulder code's below) */
static uint32_t pad_action_bit(int a) {
	switch (a) {
	case PBA_CROSS: return CROSS; case PBA_CIRCLE: return CIRCLE; case PBA_SQUARE: return SQUARE; case PBA_TRIANGLE: return TRIANGLE;
	case PBA_START: return START; case PBA_SELECT: return SELECT;
	case PBA_UP: return UP; case PBA_DOWN: return DOWN; case PBA_LEFT: return LEFT; case PBA_RIGHT: return RIGHT;
	case PBA_L3: return L3; case PBA_R3: return R3;
	default: return 0;
	}
}
_Static_assert(SDL_GAMEPAD_BUTTON_SOUTH == 0 && SDL_GAMEPAD_BUTTON_BACK == 4 && SDL_GAMEPAD_BUTTON_START == 6 && SDL_GAMEPAD_BUTTON_RIGHT_STICK == 8 &&
               SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER == 10 && SDL_GAMEPAD_BUTTON_DPAD_RIGHT == 14 && SDL_GAMEPAD_BUTTON_MISC1 == 15 && SDL_GAMEPAD_BUTTON_TOUCHPAD == 20,
               "padbind.h numbers the buttons as SDL does");
static int pad_input_down(SDL_Gamepad *pad, int in) {   /* an input as held now (a trigger: past its press point) */
	if (in == PBI_LTRIG || in == PBI_RTRIG) return ptrig[in - PBI_LTRIG];
	return pad && in >= 0 && SDL_GetGamepadButton(pad, (SDL_GamepadButton)in);
}
/* The two shoulder pairs, whichever physical pair each is ("shoulder_buttons": the triggers by default are pad_main).
 * pad_main: the game's L and R; with the touch cursor up (the other pair held) a press is the cursor's touch, like
 * Cross (two cursors: both go down), and a press that touched sends no L/R until it is let go, whatever the other pair
 * does meanwhile. pad_second: held, the touch cursor (left: the front panel, right: the rear; right wins when both are
 * held); a game playing a PS TV has no touch, and there it is the pad's L2 and R2. k: 0 left, 1 right. */
static void pad_main(SDL_Gamepad *pad, int k, int dn) {
	(void)pad;
	int *on = k ? &rtrig_on : &ltrig_on; const uint32_t bit = k ? RTRIG : LTRIG;
	if (dn && !*on) { *on = 1; if (cur_mode) { cur_trig[k] = trig_touch[k] = 1; } else buttons |= bit; }
	else if (!dn && *on) { *on = 0; buttons &= ~bit; cur_trig[k] = trig_touch[k] = 0; }
	cur_down = cur_mode && (cur_cross || cur_trig[0] || cur_trig[1]);
}
static int book_bag_slots(void) {
    uint64_t frame=display_frames(), seen=__atomic_load_n(&book_bag_frame,__ATOMIC_RELAXED);
    if (!seen || frame-(seen>>4)>2 || !book_controls() || display_pstv_active() || !book_in_play(frame)) return 0;
    return settings_int("book_backpack_shortcuts",1) ? (int)(seen&15) : 0;
}
/* Guest touch coordinates. The normal mouse path undoes layout transforms
 * before reaching this point, so synthetic taps use original slot centers. */
static int book_tap_slot(int slot) {
    int slots=book_bag_slots();
    if (!slots || slot<0 || (slot!=8 && (slots==1 || slot>=slots)) || cur_down || cursor_lock || ltrig_on || rtrig_on || touch_down || mouse_rear_down) return 0;
    uint64_t frame=display_frames();
    uint64_t last=__atomic_load_n(&book_tap_state,__ATOMIC_RELAXED);
    if (last && frame-(last>>4)<7) return 0;
    __atomic_store_n(&book_tap_state, (frame<<4) | (unsigned)(slots==3 && slot<3 ? slot+10 : slot), __ATOMIC_RELAXED);
    return 1;
}
int window_book_slot_points(float *xs, float *ys, float *size) {
    int slots=book_bag_slots();
    if (!win || !slots) return 0;
    BookLayout p=window_book_custom_hud() ? book_read_layout() : book_defaults();
    float k=p.pct[3]*.01f;
    float sy=window_book_hud_projection(), anchor=sy==.9f ? .5f : 1.f;
    float x0,y0,x1,y1;
    touch_to_point(0,0,&x0,&y0);
    touch_to_point(1920,1088,&x1,&y1);
    for (int slot=0;slot<9;slot++) {
        float u=(slots==3 ? 775+71*slot : slot>=4 ? 922-75*(slot-4) : 698+75*slot)*.001f;
        float v=slots==3 ? .852f : slot>=4 ? .730f : .865f;
        if (slot==8) { u=.988f; v=.851f; }
        else if (slots==8) { u-=.008f; v-=.003f; }
        u=.6f+p.x[3]*.001f+(u-.6f)*k;
        v=.72f+p.y[3]*.001f+(v-.72f)*k;
        v=anchor+(v-anchor)*sy;
        xs[slot]=x0+(x1-x0)*u; ys[slot]=y0+(y1-y0)*v;
    }
    *size=fmaxf(12.f,(y1-y0)*sy*.027f*k);
    return slots;
}
int window_book_bag_chord_slots(void) {
	return book_bag_held ? book_bag_slots() : 0;
}
static int book_quick_heal(void) {
	if (!book_controls() || display_pstv_active() || cur_down || cursor_lock || ltrig_on ||
	    rtrig_on || touch_down || mouse_rear_down || !settings_int("book_quick_heal", 1)) return 0;
	uint64_t frame = display_frames();
	if (!book_in_play(frame)) return 0;
	__atomic_store_n(&book_tap_state, (frame<<4) | 9, __ATOMIC_RELAXED);
	return 1;
}
static void pad_second(SDL_Gamepad *pad, int k, int dn) {
	if (display_pstv_active()) { const uint32_t bit = k ? PAD_R2 : PAD_L2; if (dn) buttons |= bit; else buttons &= ~bit; return; }
	if (k) rb_held = dn; else lb_held = dn;
	if (!lb_held && !rb_held) book_heal_held = 0;
	if (dn && lb_held && rb_held && !book_heal_held && pbind.in[PBA_QUICK_HEAL] == PBI_NONE)
		book_heal_held = book_quick_heal();
	/* While aiming Karma, hold the front bumper to select a power.
	 * Releasing it returns to the same rear target without carrying a press across. */
	if (dn && !k && cursor_lock == 2) {
		cur_x[0] = 1500; cur_y[0] = 68;
	} else if (dn && cursor_lock) {
		cursor_lock = 0;
		cur_used_l = cur_used_r = 0;
	}
	int m = rb_held ? 2 : lb_held ? 1 : cursor_lock;
	if (m != cur_mode) { cur_cross = cur_trig[0] = cur_trig[1] = 0; cur2_on = 0; cur_used_l = cur_used_r = 0; }   /* a cursor touch (and the split) ends with its mode */
	if (m && !cur_mode && pad && pad_input_down(pad, pbind.in[PBA_CROSS])) { cur_cross = 1; buttons &= ~CROSS; }   /* Cross already held: it's the touch now, not Cross */
	if (m && !cur_mode) for (int j = 0; j < 2; j++) if (j ? rtrig_on : ltrig_on) { cur_trig[j] = trig_touch[j] = 1; buttons &= ~(j ? RTRIG : LTRIG); }   /* L or R already held: the touch too */
	cur_mode = m;
	cur_down = m && (cur_cross || cur_trig[0] || cur_trig[1]);
}
/* display.c's layout card is offered only with a controller there: SDL's own list too, before the loop has seen its event */
static int pad_connected;   /* (the window loop's gamepad, for other threads) */
int window_gamepad_connected(void) { return __atomic_load_n(&pad_connected, __ATOMIC_RELAXED) || (active && SDL_HasGamepad()); }
/* keyboard or mouse tried to play the game in the PS TV layout, a controller's only: the notice why, once a run */
static int kbm_pstv_said;
static void kbm_used(void) {
	if (kbm_pstv_said || !display_pstv_active()) return;
	kbm_pstv_said = 1;
	overlay_toast_titled("Controller layout", "The PS TV layout is for a controller: keyboard and mouse don't play the game in it. For them, choose touch controls when the game starts (or [F10] > Game > Controller layout).", 10.0);
}
/* a controller input pressed or let go (a button's id, or a trigger past its press point): whatever it is bound to */
static void toggle_mouse_look(void) {
	if (!book_controls() || overlay_is_open() || overlay_dialog_active()) return;
	int look = !settings_int("mouse_look", 1);
	settings_set_int("mouse_look", look);
	settings_save();
	overlay_toast_titled("Mouse look", look ? "On" : "Off - cursor released", 1.5);
}
/* Input thread only. Acquire on first press. When already locked,
 * distinguish a tap to cycle from a hold to release before switching. */
enum { TARGET_TAB = 1, TARGET_MOUSE, TARGET_PAD };
static int target_button, target_cycle;
static uint64_t target_start;
static void book_target_hold(void) {
    if (target_button && now_us() - target_start >= 400000) {
        window_book_release_target();
        target_button = 0;
    }
}
static void book_target_press(int button, int down) {
    if (down) {
        if (target_button) return;
        target_button = button;
        target_start = now_us();
        int state = window_book_r3_state();
        target_cycle = state == BOOK_LOCKED;
        if (!state) __atomic_store_n(&book_lock, BOOK_ACQUIRE, __ATOMIC_RELAXED);
    } else if (target_button == button) {
        book_target_hold();
        if (target_button && target_cycle) {
            int locked = BOOK_LOCKED;
            __atomic_compare_exchange_n(&book_lock,&locked,BOOK_RELEASE_FOR_NEXT,0,__ATOMIC_RELAXED,__ATOMIC_RELAXED);
        }
        target_button = 0;
    }
}
static int book_target_event(const SDL_Event *event) {
    static int tab_down;
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST) tab_down = target_button = 0;
    int keyboard = event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP;
    if (keyboard) {
        if (event->key.key != SDLK_TAB) return 0;
        if (event->type == SDL_EVENT_KEY_UP) {
            int consumed = tab_down;
            tab_down = 0;
            book_target_press(TARGET_TAB, 0);
            return consumed;
        }
        if (event->key.repeat) return tab_down;
        tab_down = 0;
        if (event->key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_GUI | SDL_KMOD_SHIFT)) return 0;
    } else {
        if ((event->type != SDL_EVENT_MOUSE_BUTTON_DOWN && event->type != SDL_EVENT_MOUSE_BUTTON_UP) ||
            event->button.button != SDL_BUTTON_MIDDLE) return 0;
        if (event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
            book_target_press(TARGET_MOUSE, 0);
            return 1;
        }
    }
    if (!book_controls() || display_pstv_active() || cur_mode ||
        !settings_int("book_r3_lock", 0) || !book_combat_active()) return 0;
    if (keyboard) tab_down = 1;
    kbm_used();
    kbm_auto = 1;
    book_target_press(keyboard ? TARGET_TAB : TARGET_MOUSE, 1);
    return 1;
}
static int book_shortcut(SDL_Keycode key, int repeat) {
	if (!book_controls()) return 0;
	int action = window_key_action(key);
	if (action == KB_MOUSE_LOOK) { if (!repeat) toggle_mouse_look(); return 1; }
	if (action == KB_QUICK_HEAL) { if (!repeat) book_quick_heal(); return 1; }
	return 0;
}
static void pad_input(SDL_Gamepad *pad, int in, int dn) {
	if (!pb_loaded) kb_reload();
	const int a = pb_find(&pbind, in);
	if (book_controls()) {
		if (in == book_bag_modifiers[book_bag_modifier()]) {
			if (dn) {
				book_bag_held = settings_int("book_bag_chords", 1) && book_bag_slots();
				book_bag_modifier_consumed = book_bag_held && a != PBA_L2 && a != PBA_R2;
				if (book_bag_modifier_consumed) return;
			} else {
				book_bag_held = 0;
				if (book_bag_modifier_consumed) { book_bag_modifier_consumed = 0; return; }
			}
		}
		for (int i = 0; i < BOOK_BAG_BUTTONS; i++) {
			if (in != book_bag_bindings[i].input) continue;
			unsigned bit = 1u << i;
			if (!dn && (book_bag_consumed & bit)) {
				book_bag_consumed &= ~bit;
				return;
			}
			/* A front-panel press owns the whole drag, even if a backpack
             * slot shares its button or the HUD changes during the hold. */
            if (cur_mode == 1 && a == PBA_CROSS) break;
            int capacity = dn ? window_book_bag_chord_slots() : 0;
			int slot = capacity ? book_bag_slot(capacity, book_bag_target(i)) : -1;
			if (slot >= 0) {
				book_bag_consumed |= bit;
				book_tap_slot(slot);
				return;
			}
			break;
		}
	}
	if (a < 0) return;
	if (a >= PBA_SLOT1) { if (dn) book_tap_slot(a-PBA_SLOT1); return; }
	if (a == PBA_QUICK_HEAL) { if (dn) book_quick_heal(); return; }
	if (a == PBA_MOUSE_LOOK) { if (dn) toggle_mouse_look(); return; }
	if (a == PBA_L || a == PBA_R) pad_main(pad, a == PBA_R, dn);
	else if (a == PBA_L2 || a == PBA_R2) pad_second(pad, a == PBA_R2, dn);
	else if ((a == PBA_L3 || a == PBA_R3) && book_controls() && !display_pstv_active()) {
		int targeting = a == PBA_R3 && settings_int("book_r3_lock", 0);
        if (targeting && !cursor_lock && !lb_held && !rb_held && book_combat_active()) {
            book_target_press(TARGET_PAD, dn);
            return;
        }
        if (settings_int("book_camera_clicks", 0) || (targeting && (rb_held || cursor_lock))) {
			if (!dn || overlay_is_open() || overlay_dialog_active()) return;
			int mode = a == PBA_L3 ? 1 : 2;
			if (lb_held || rb_held) {
				if (mode == (rb_held ? 2 : 1)) cursor_lock = mode;
			} else if (cursor_lock) {
				cursor_lock = 0;
				pad_second(pad, 0, 0);
			} else if (a == PBA_L3) book_switch_camera();
			else if (book_camera_on()) __atomic_store_n(&book_reset_pending, 1, __ATOMIC_RELAXED);
			else motion_recenter();
			return;
		}
		if (dn && a == PBA_R3) motion_recenter();
		if (dn && !lb_held && !rb_held) {
			int mode = a == PBA_L3 ? 1 : 2;
			cursor_lock = cursor_lock == mode ? 0 : mode;
			/* Reuse the normal panel transition, with both bumpers up. */
			pad_second(pad, 0, 0);
		}
	} else if (a == PBA_CROSS && (cur_mode || cur_down || cur_cross)) {
		if (dn && cur_mode == 1 && !cur_down && book_controls())
			book_pickup_until = now_us() + 50000;
		cur_cross = dn && cur_mode;            /* Cross is the touch while the cursor's pair is held */
		cur_down = cur_mode && (cur_cross || cur_trig[0] || cur_trig[1]);
		if (!dn) buttons &= ~CROSS;            /* (a Cross pressed before the pair, let go after) */
	} else {
		if (a == PBA_R3 && dn) motion_recenter();   /* R3 (the Vita has no stick clicks): the gyro's heading becomes straight ahead */
		if (dn) buttons |= pad_action_bit(a); else buttons &= ~pad_action_bit(a);
	}
}
static void pad_resync(SDL_Gamepad *pad) {   /* L and R as held now (the menu closing): no event says so */
	for (int k = 0; k < 2; k++) {
		ptrig[k] = pad && SDL_GetGamepadAxis(pad, k ? SDL_GAMEPAD_AXIS_RIGHT_TRIGGER : SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 12000;
		if (pad) pad_main(pad, k, pad_input_down(pad, pbind.in[k ? PBA_R : PBA_L]));
	}
}

typedef struct { void *(*fn)(void *); void *arg; } Game;
static void *game_main(void *p) { Game *g = p; g->fn(g->arg); return 0; }

/* (re)create the GPU-side texture + transfer buffer that the CPU frame is uploaded into, when its
 * size changes; returns 0 if the GPU texture isn't ready (e.g. device/window not yet claimed) */
static SDL_GPUTexture *src_tex;
static SDL_GPUTransferBuffer *xfer;
static uint32_t stw, sth;
static int ensure_src_texture(uint32_t w, uint32_t h) {
	if (src_tex && stw == w && sth == h) return 1;
	if (src_tex) SDL_ReleaseGPUTexture(gpu, src_tex);
	if (xfer) SDL_ReleaseGPUTransferBuffer(gpu, xfer);
	SDL_GPUTextureCreateInfo tci = {
		.type = SDL_GPU_TEXTURETYPE_2D, .format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
		.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER, .width = w, .height = h, .layer_count_or_depth = 1, .num_levels = 1,
		.sample_count = SDL_GPU_SAMPLECOUNT_1,
	};
	src_tex = SDL_CreateGPUTexture(gpu, &tci);
	SDL_GPUTransferBufferCreateInfo xci = { .usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, .size = 4 * w * h };
	xfer = src_tex ? SDL_CreateGPUTransferBuffer(gpu, &xci) : 0;
	stw = w; sth = h;
	return src_tex && xfer;
}

/* run fn(arg) as the game; with a window, on its own thread while this one shows frames */
void window_run(void *(*fn)(void *), void *arg) {
	if (book_controls()) {
		cur_y[1] = 544;
#ifdef _WIN32
		SDL_SetHintWithPriority(SDL_HINT_XINPUT_ENABLED, "1", SDL_HINT_DEFAULT);
#endif
	}
	const char *hl = getenv("RECOMP_HEADLESS");
	if ((hl && *hl && *hl != '0') || !SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
		if (!(hl && *hl && *hl != '0')) fprintf(stderr, "no window (%s): running headless\n", SDL_GetError());
		/* RECOMP_GFX=gpu needs an SDL_GPUDevice even here: gfx_gpu.c never presents to a window
		 * swapchain (window.c's own present loop below does that, for the software backend's
		 * frame, and isn't reached in headless mode) -- it only renders into its own offscreen
		 * colour/depth textures and reads them back for RECOMP_SHOT/window_present, neither of
		 * which needs a window. SDL_GPU itself still needs SDL_INIT_VIDEO initialised. */
		extern void *gfx_gpu_create_device(void);
		if (SDL_Init(SDL_INIT_VIDEO)) gpu = gfx_gpu_create_device();
		fn(arg);
		return;
	}
	int scale = getenv("RECOMP_SCALE") ? atoi(getenv("RECOMP_SCALE")) : 1;
	if (scale < 1) scale = 1;
	const int book = book_controls();
#ifdef __APPLE__
    __atomic_store_n(&book_pacing, book, __ATOMIC_RELAXED);
#endif
	const int launch_display = book_display_choice = book ? book_launch_display() : BOOK_DISPLAY_NATIVE;
	const int width = book_displays[launch_display].width, height = book_displays[launch_display].height;
	const char *name = getenv("RECOMP_GAME_NAME");
	win = SDL_CreateWindow(name && *name ? name : "Project Nativ",
	                       width ? width : 960 * scale, height ? height : 544 * scale,
	                       SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
	if (win && width) {
		if (SDL_GetWindowPixelDensity(win) != 1.0f) window_resize_pixels(width, height);
		int pixels_w, pixels_h;
		if (SDL_GetWindowSizeInPixels(win, &pixels_w, &pixels_h))
			fprintf(stderr, "    window: startup resolution %dx%d (requested %dx%d)\n", pixels_w, pixels_h, width, height);
	}
	{	/* the app icon (assets/brand): the install's, as vitarecomp run names it (an AppImage's moves on every start), else
		 * the one the build saw */
		const char *ip = getenv("RECOMP_ICON");
#ifdef RECOMP_ICON
		if (!ip) ip = RECOMP_ICON;
#endif
		SDL_Surface *icon = ip ? SDL_LoadPNG(ip) : NULL; if (icon) { SDL_SetWindowIcon(win, icon); SDL_DestroySurface(icon); }
	}
	SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
	{ extern void *gfx_gpu_create_device(void); gpu = gfx_gpu_create_device(); }
	if (gpu) SDL_ClaimWindowForGPUDevice(gpu, win);
	if (gpu) {
		/* the swapchain's present mode. On Vulkan, mailbox where the display has it: with vsync (fifo) this loop's submit
		 * waits for the swapchain image on the GPU's one queue, and every scene the game submits after it waits out the
		 * refresh too. Killzone's CPU reads of its exposure target waited ~6 ms each: 40 fps windowed against 66 headless
		 * (RTX laptop, 2026-10-26), 47 with mailbox. Mailbox normally returns immediately, so this loop paces itself (self_paced, below).
		 * Metal blocks the CPU in nextDrawable instead, not the queue: vsync there. RECOMP_PRESENT_MODE=fifo|mailbox|immediate */
		const char *pe = getenv("RECOMP_PRESENT_MODE"), *dv = SDL_GetGPUDeviceDriver(gpu);
		/* (with mailbox, Killzone at 3x and 21:9 lost the device in about half its runs: the FRAGCOLOR copy, a blit since,
		 * gfx_gpu.c fetch_blit) */
		SDL_GPUPresentMode pm = pe ? (!strcmp(pe, "immediate") ? SDL_GPU_PRESENTMODE_IMMEDIATE : !strcmp(pe, "mailbox") ? SDL_GPU_PRESENTMODE_MAILBOX : SDL_GPU_PRESENTMODE_VSYNC)
		                           : dv && !strcmp(dv, "vulkan") ? SDL_GPU_PRESENTMODE_MAILBOX : SDL_GPU_PRESENTMODE_VSYNC;
		if (pm != SDL_GPU_PRESENTMODE_VSYNC && SDL_WindowSupportsGPUPresentMode(gpu, win, pm) && SDL_SetGPUSwapchainParameters(gpu, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, pm)) { self_paced = 1; base_pm = pm; }
		fprintf(stderr, "    window: present mode %s\n", !self_paced ? "vsync" : pm == SDL_GPU_PRESENTMODE_MAILBOX ? "mailbox" : "immediate");
	}
	/* frames the swapchain may have queued for presentation (SDL's default 2): each one is a refresh
	 * between a game's flip and the screen. 1 here -- with the frame picked after the drawable wait
	 * (the present loop) -- is the Vita's single flip; games time their audio against that (Uncharted's
	 * cutscene dialogue ran ~47 ms ahead of the mouths with 2 and the frame picked first, 2026-10-09).
	 * settings "frames_in_flight" 1..3 (RECOMP_FRAMES_IN_FLIGHT wins) */
	if (gpu) {
		frames_in_flight = getenv("RECOMP_FRAMES_IN_FLIGHT") ? atoi(getenv("RECOMP_FRAMES_IN_FLIGHT")) : settings_int("frames_in_flight", 1);
		if (frames_in_flight < 1) frames_in_flight = 1; if (frames_in_flight > 3) frames_in_flight = 3;
		if (!SDL_SetGPUAllowedFramesInFlight(gpu, (Uint32)frames_in_flight)) { fprintf(stderr, "frames in flight %d refused (%s): SDL's 2\n", frames_in_flight, SDL_GetError()); frames_in_flight = 2; }
	}
	if (!gpu) fprintf(stderr, "no GPU device (%s): presenting nothing\n", SDL_GetError());
	/* the overlay's own settings (its Display page), read once here the same way render_scale_init
	 * (gfx_gpu.c) reads "render_scale": the environment doesn't override these two, there being no
	 * scripted test that cares what the window looks like */
	{ char b[16]; settings_str("aspect", "fit", b, sizeof b);
	  aspect_mode = !strcmp(b, "stretch") ? ASPECT_STRETCH : !strcmp(b, "fill") ? ASPECT_FILL : ASPECT_FIT; }   /* window_set_aspect also saves: read it in directly instead, nothing changed yet */
	const int fullscreen = book ? launch_display == BOOK_DISPLAY_NATIVE : settings_int("fullscreen", 0);
	if (fullscreen) SDL_SetWindowFullscreen(win, true);
	if (book && win) __atomic_store_n(&book_output_wide, book_output_is_16_10(launch_display), __ATOMIC_RELAXED);
	fullscreen_render_scale(fullscreen);
	/* A minimized Vulkan window may have no swapchain until restored.
	 * ImGui requires a valid target format even before its first frame. */
	SDL_GPUTextureFormat overlay_fmt = gpu ? SDL_GetGPUSwapchainTextureFormat(gpu, win) : SDL_GPU_TEXTUREFORMAT_INVALID;
	if (overlay_fmt != SDL_GPU_TEXTUREFORMAT_INVALID) overlay_init(gpu, win, overlay_fmt);
	SDL_Gamepad *pad = 0;
	int pad_back = 0, pad_start = 0, pad_combo_latch = 0;
	uint64_t last_overlay_t = 0;
	active = 1;
	Game g = {fn, arg};
	pthread_t t;
	pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 64u << 20);
	pthread_create(&t, &at, game_main, &g);
	for (;;) {
		SDL_Event e;
		finger_script();
		while (SDL_PollEvent(&e)) {
			/* _exit, not SDL_Quit()+exit(): the game thread is still running and may be mid-call
			 * into SDL (audio_output, window_present) or guest code; tearing down SDL subsystems
			 * out from under it raced into a SIGSEGV at a null host function pointer. The OS
			 * reclaims everything on process exit; skip the unsafe graceful-shutdown step. */
			/* (a close request asks first: the quit card, overlay.cpp; a second one while it's up quits) */
			if (e.type == SDL_EVENT_QUIT && !overlay_quit_confirm()) { extern void host_summary(const char *why); extern void gfx_gpu_quit(void); host_summary("window closed"); gfx_gpu_quit(); _exit(0); }   /* the import histogram and the stubbed-import list land in the log */
			if (e.type == SDL_EVENT_QUIT) { buttons = 0; touch_down = 0; gamepad_touch_release(); continue; }
			/* fullscreen however it was entered or left -- the window's own button (macOS's green one), the OS's
			 * shortcut, the menu -- is the setting: the next game starts the same way */
			if ((e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) && settings_int("fullscreen", 0) != (e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN)) {
				settings_set_int("fullscreen", e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN); settings_save();
				fullscreen_render_scale(e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN);
			}
			if (book && book_display_choice == BOOK_DISPLAY_NATIVE && e.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED)
				__atomic_store_n(&book_output_wide, book_output_is_16_10(BOOK_DISPLAY_NATIVE), __ATOMIC_RELAXED);
			/* the overlay itself: always live, open or not, so it can always be reached and always
			 * closed. Opening (or re-opening by the same gamepad combo) clears whatever buttons/touch
			 * were down so the game never sees them as still held on resume. */
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F10) { overlay_toggle(); if (overlay_is_open()) { buttons = 0; touch_down = 0; gamepad_touch_release(); } }
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_ESCAPE) { if (overlay_is_open()) { if (!overlay_cancel_rebind()) overlay_close(); } else overlay_bar_dismiss(); }   /* (a rebind waiting: Escape cancels it; closed: Escape hides the menu bar and its menus) */
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE) { overlay_toggle(); if (overlay_is_open()) { buttons = 0; touch_down = 0; gamepad_touch_release(); } }
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) pad_back = 1;
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == SDL_GAMEPAD_BUTTON_BACK) { pad_back = 0; pad_combo_latch = 0; }
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e.gbutton.button == SDL_GAMEPAD_BUTTON_START) pad_start = 1;
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_UP && e.gbutton.button == SDL_GAMEPAD_BUTTON_START) { pad_start = 0; pad_combo_latch = 0; }
			if (pad_back && pad_start && !pad_combo_latch) { pad_combo_latch = 1; overlay_toggle(); if (overlay_is_open()) { buttons = 0; touch_down = 0; gamepad_touch_release(); } }
			/* exclusive while open: the menu gets every key/mouse/gamepad event instead of the game
			 * (which is paused anyway -- display.c) */
			if (overlay_is_open()) { overlay_process_event(&e); continue; }
			/* the save-data dialog waiting on the player (overlay_dialog_active): it has the keys and the mouse;
			 * the game is polling the dialog, not the pad */
			if (overlay_dialog_active()) { overlay_process_event(&e); continue; }
			/* closed: ImGui still sees the mouse (and the window's focus/enter/leave), so the menu bar can
			 * show on a hover at the top edge; a press or a move it has claimed (the pointer over the bar,
			 * a menu or the pull tab, as of the last frame drawn) never becomes a touch below. A release
			 * always falls through: letting a touch go is never wrong, and a click that began on the
			 * picture then dragged onto the bar ends as the game's (ImGui doesn't claim a drag that began
			 * outside it: its MouseDownOwned). Keys and the pad stay the game's -- the bar is pointer-only. */
			if (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_WHEEL ||
			    e.type == SDL_EVENT_WINDOW_MOUSE_ENTER || e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE || e.type == SDL_EVENT_WINDOW_FOCUS_GAINED || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
				overlay_process_event(&e);
				if (overlay_mouse_captured() && e.type != SDL_EVENT_MOUSE_BUTTON_UP) continue;
			}
			/* a touchscreen's fingers (screen_finger). SDL also makes the first finger the mouse (which == SDL_TOUCH_MOUSEID):
			 * that stops here, after the menu bar has seen it, so a tap never fires, looks, captures the mouse or switches
			 * the input to keyboard + mouse */
			if (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) { screen_finger(&e); continue; }
			if ((e.type == SDL_EVENT_MOUSE_MOTION && e.motion.which == SDL_TOUCH_MOUSEID) || ((e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP) && e.button.which == SDL_TOUCH_MOUSEID)) continue;
			if (book_target_event(&e)) continue;
			if (e.type == SDL_EVENT_MOUSE_WHEEL && e.wheel.y && book_bag_slots()>=4 &&
                settings_int("book_wheel_weapons",1)) {
                float dy=e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                static int last_weapon;
                int count=book_bag_slots()-3;
                if (count>0) {
                    int next=(last_weapon+(dy>0 ? 1 : count-1))%count;
                    if (book_tap_slot(next ? next+3 : 0)) last_weapon=next;
                }
                continue;
            }
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key) {
                int slots=book_bag_slots();
                if (slots && kb_binds[KB_SLOT1+8].kc==e.key.key) {
                    if (!e.key.repeat) { kbm_used(); kbm_auto=1; book_tap_slot(8); }
                    continue;
                }
                int slot=0;
                while (slots>=3 && slot<slots && kb_binds[KB_SLOT1+slot].kc!=e.key.key) ++slot;
                if (slots>=3 && slot<slots) {
                    if (!e.key.repeat) { kbm_used(); kbm_auto=1; book_tap_slot(slot); }
                    continue;
                }
            }
            if (e.type == SDL_EVENT_KEY_DOWN && !(e.key.key == SDLK_RETURN && (SDL_GetModState() & SDL_KMOD_ALT)) &&
			    book_shortcut(e.key.key, e.key.repeat)) continue;
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_RETURN && (SDL_GetModState() & SDL_KMOD_ALT)) window_set_fullscreen(!window_get_fullscreen());
			if (e.type == SDL_EVENT_KEY_DOWN && !overlay_is_open() && (e.key.key == SDLK_MINUS || e.key.key == SDLK_KP_MINUS || e.key.key == SDLK_EQUALS || e.key.key == SDLK_KP_PLUS)) {
				/* the master volume in 5% steps: - and = beside Backspace, - and + on the keypad */
				int up = e.key.key == SDLK_EQUALS || e.key.key == SDLK_KP_PLUS, pct = (int)lroundf((float)settings_float("volume", 1.0) * 100.0f);
				pct = up ? (pct + 5) / 5 * 5 : (pct - 1) / 5 * 5; if (pct < 0) pct = 0; if (pct > 100) pct = 100;
				settings_set_float("volume", pct / 100.0f); settings_save();
				char vm[32]; snprintf(vm, sizeof vm, "%d%%", pct); overlay_toast_titled("Volume", vm, 1.5);
			}
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F12) { extern void gfxcap_request(void); gfxcap_request(); fprintf(stderr, "capture requested (F12)\n"); }
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F1) metrics_osd_cycle();
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F5) {   /* a marker in the log: "that just happened" for a bug report (a doubled voice line, a glitch) */
				static int n; n++; extern uint64_t display_frames(void);
				fprintf(stderr, "user mark %d at frame %llu\n", n, (unsigned long long)display_frames());
				{ extern void gfx_gpu_history_save(int mark); gfx_gpu_history_save(n); }   /* and the frames before it (gfx_gpu.c: F5's frame history) */
				char b[48]; snprintf(b, sizeof b, "Mark %d at frame %llu", n, (unsigned long long)display_frames()); overlay_toast_titled("Marked in the log", b, 2.0);
			}
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F6) {   /* a VERIFY build's 60/30 A/B capture (verify.c sets window_f6) */
				if (window_f6) window_f6(); else fprintf(stderr, "F6: the A/B capture needs the verify build (vitarecomp build <title> verify)\n");
			}
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F9) {   /* a VERIFY build's hand-held count window (verify.c sets window_f9) */
				if (window_f9) window_f9(); else fprintf(stderr, "F9: count windows need the verify build (vitarecomp build <title> verify)\n");
			}
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F8) raw_look_toggle();   /* the experimental raw mouse look (hooks.c) */
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F4) { extern void gfx_gpu_fsr_toggle(void); gfx_gpu_fsr_toggle(); }   /* FSR 3.1 anti-aliasing off and on, live (RECOMP_FSR: gfx_gpu.c) */
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F7) { extern void camera_light_toggle(void); camera_light_toggle(); }   /* the rear camera's lamp (camera.c: Uncharted's hold-it-to-the-light puzzles) */
			if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) window_book_release_target();
            if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) __atomic_store_n(&book_camera_keys, 0, __ATOMIC_RELAXED);
			if ((e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP) && book_controls()) {
				SDL_Keycode k = e.key.key;
				int down = e.type == SDL_EVENT_KEY_DOWN;
				if (down && !e.key.repeat && k == SDLK_F3 && window_key_action(k) < 0 && !overlay_is_open() && !overlay_dialog_active()) {
					book_switch_camera();
				}
                book_look_key(k, e.key.scancode, down, e.key.repeat);
			}
			if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F2) { extern void gfx_gpu_render_scale_cycle(void); gfx_gpu_render_scale_cycle(); }   /* the GPU backend's internal resolution, 1x -> 2x -> ... -> 6x, from the next frame */
			if ((e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) || e.type == SDL_EVENT_KEY_UP) {   /* the bound keys (kb_binds) */
				int i = window_key_action(e.key.key), dn = e.type == SDL_EVENT_KEY_DOWN;
				if (e.key.key == SDLK_RETURN && dn && (SDL_GetModState() & SDL_KMOD_ALT)) continue;   /* (Alt+Enter is the fullscreen toggle, not a button) */
				/* settings "menu_keys" 1: with the D-pad and Cross bound elsewhere, the keys every PC menu answers to still work:
				 * the arrows the D-pad, Enter Cross, Escape Start (the menu closed) */
				if (i < 0 && settings_int("menu_keys", 0) && !display_pstv_active()) {
					uint32_t alias = e.key.key == SDLK_UP ? UP : e.key.key == SDLK_DOWN ? DOWN : e.key.key == SDLK_LEFT ? LEFT : e.key.key == SDLK_RIGHT ? RIGHT
					               : e.key.key == SDLK_RETURN ? CROSS : e.key.key == SDLK_ESCAPE && !overlay_is_open() ? START : 0;
					if (alias) { if (dn) { buttons |= alias; kbm_used(); kbm_auto = 1; } else buttons &= ~alias; }
				}
				if (i >= 0 && dn && e.key.key == SDLK_TAB && (SDL_GetModState() & SDL_KMOD_ALT)) i = -1;   /* (Alt+Tab is Windows', not Start) */
				if (i >= 0 && i < KB_SLOT1) {
					kb_binds[i].held = dn;
					if (kb_binds[i].bit && !display_pstv_active()) { if (dn) buttons |= kb_binds[i].bit; else buttons &= ~kb_binds[i].bit; }   /* (the PS TV layout: a controller's only, kbm_used) */
					if (dn) { kbm_used(); kbm_auto = 1; snprintf(kbm_why, sizeof kbm_why, "the key %s", SDL_GetKeyName(e.key.key)); }
				}
			}
			if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad && (pad = SDL_OpenGamepad(e.gdevice.which)) != 0) {
				__atomic_store_n(&pad_connected, 1, __ATOMIC_RELAXED);
				/* a DS4/DualSense's gyroscope and accelerometer stream only once asked for (SDL's HIDAPI driver) */
				int g = SDL_GamepadHasSensor(pad, SDL_SENSOR_GYRO) && SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_GYRO, true);
				int a = SDL_GamepadHasSensor(pad, SDL_SENSOR_ACCEL) && SDL_SetGamepadSensorEnabled(pad, SDL_SENSOR_ACCEL, true);
				pad_gyro = g && a;
				fprintf(stderr, "gamepad: %s%s%s\n", SDL_GetGamepadName(pad) ? SDL_GetGamepadName(pad) : "?", SDL_GetNumGamepadTouchpads(pad) > 0 ? ", touchpad" : "", pad_gyro ? ", gyro" : "");
			}
			if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) { target_button = 0; window_book_release_target(); SDL_CloseGamepad(pad); pad = 0; __atomic_store_n(&pad_connected, 0, __ATOMIC_RELAXED); pad_gyro = 0; __atomic_store_n(&book_look_axes, 0x8080, __ATOMIC_RELAXED); motion_lost(); gamepad_touch_release(); buttons = 0; for (int i = 0; i < 4; i++) { sticks[i] = 128; pad_raw[i] = 0; } }
			if (e.type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE) {
				if (e.gsensor.sensor == SDL_SENSOR_ACCEL) motion_feed_accel(e.gsensor.data, e.gsensor.sensor_timestamp);
				else if (e.gsensor.sensor == SDL_SENSOR_GYRO) motion_feed_gyro(e.gsensor.data, e.gsensor.sensor_timestamp);
			}
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e.gaxis.value > 16000 || e.gaxis.value < -16000))) {
				kbm_auto = 0; snprintf(kbm_why, sizeof kbm_why, e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? "pad button %d" : "pad axis %d", e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? e.gbutton.button : e.gaxis.axis);
			}   /* the pad in hand: auto's choice */
			if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_UP) pad_input(pad, e.gbutton.button, e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);   /* (the bindings: padbind.h) */
			if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
				/* a trigger is pressed past ~37%, released under ~24% (no chatter at the edge) */
				const int k = e.gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, was = ptrig[k];
				if (!was && e.gaxis.value > 12000) ptrig[k] = 1;
				else if (was && e.gaxis.value < 8000) ptrig[k] = 0;
				if (ptrig[k] != was) pad_input(pad, PBI_LTRIG + k, ptrig[k]);
			}
			if (e.type == SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN || e.type == SDL_EVENT_GAMEPAD_TOUCHPAD_MOTION || e.type == SDL_EVENT_GAMEPAD_TOUCHPAD_UP) {
				int f = e.gtouchpad.finger;
				if (e.gtouchpad.touchpad == 0 && f >= 0 && f < TP_FINGERS) {
					if (e.type == SDL_EVENT_GAMEPAD_TOUCHPAD_UP) { if (hold_release(&hold_tp[f])) tp_down[f] = 0; }
					else {
						if (e.type == SDL_EVENT_GAMEPAD_TOUCHPAD_DOWN || !tp_down[f]) { tp_port[f] = rb_held; hold_down(&hold_tp[f]); }   /* the panel is chosen as the finger lands */
						float u = e.gtouchpad.x < 0 ? 0 : e.gtouchpad.x > 1 ? 1 : e.gtouchpad.x, v = e.gtouchpad.y < 0 ? 0 : e.gtouchpad.y > 1 ? 1 : e.gtouchpad.y;
						tp_x[f] = clampi((int)(u * 1920.f), 0, 1919);
						tp_y[f] = tp_port[f] ? clampi(REAR_Y0 + (int)(v * (REAR_Y1 - REAR_Y0 + 1)), REAR_Y0, REAR_Y1) : clampi((int)(v * 1088.f), 0, 1087);
						tp_down[f] = 1;
					}
				}
			}
			/* the mouse moved for real over the picture while the pad had the input (auto mode): back to keyboard +
			 * mouse, so the capture returns at once -- it used to wait for a key, the pointer loose and stopping at
			 * the window's edges after any touch of the pad (Alt still frees it; a nudge under a few points doesn't count) */
			if (!rel_on && e.type == SDL_EVENT_MOUSE_MOTION && !overlay_mouse_captured() && settings_int("mouse_look", 1) &&
			    fabsf(e.motion.xrel) + fabsf(e.motion.yrel) > 3.0f && !(SDL_GetModState() & SDL_KMOD_ALT)) { kbm_auto = 1; snprintf(kbm_why, sizeof kbm_why, "the mouse, not captured"); }
			if (rel_on && (e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)) {   /* captured: the look, and R / L */
				if (e.type == SDL_EVENT_MOUSE_MOTION && now_us() - rel_since_us < 60000) continue;
				if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && gesture_wanted()) {   /* a swipe: see window_touch_gesture_hint */
					gesture_drag = 1; touch_x = 960; touch_y = 544; touch_down = 1; hold_down(&hold_mouse[0]); gesture_t0 = now_us();
					fprintf(stderr, "    touch swipe: down (mouse, a gesture window)\n"); continue;
				}
				if (gesture_drag && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
					fprintf(stderr, "    touch swipe: up after %.0f ms, moved %d,%d\n", (now_us() - gesture_t0) / 1e3, touch_x - 960, touch_y - 544);
					gesture_drag = 0; touch_down = 0; continue;
				}
				if (gesture_drag && e.type == SDL_EVENT_MOUSE_MOTION) {   /* the touch follows the motion, 2.5 panel pixels a mouse unit (a short flick crosses a good part of the panel); the camera stays */
					touch_x = clampi(touch_x + (int)lroundf(e.motion.xrel * 2.5f), 0, 1919); touch_y = clampi(touch_y + (int)lroundf(e.motion.yrel * 2.5f), 0, 1087);
					continue;
				}
				if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && twist_wanted() && !twist_pad) {   /* a twist: see window_touch_twist_hint */
					twist_drag = 1; twist_ang = 0; twist_place(0); twist_down = 1;
					fprintf(stderr, "    touch twist: grip (mouse)\n"); continue;
				}
				if (twist_drag && e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT) {
					fprintf(stderr, "    touch twist: let go (mouse), turned %.0f deg\n", twist_ang * 57.29578f);
					twist_drag = 0; twist_down = 0; continue;
				}
				if (twist_drag && e.type == SDL_EVENT_MOUSE_MOTION) {   /* down turns clockwise: 0.4 degrees a mouse unit x "touch_twist_speed" */
					twist_ang += e.motion.yrel * 0.4f * (float)(M_PI / 180) * (float)settings_float("touch_twist_speed", 1.0);
					twist_place(twist_ang); continue;
				}
				if (e.type == SDL_EVENT_MOUSE_MOTION) {
					int qx = (int)lroundf(e.motion.xrel * 256.0f), qy = (int)lroundf(e.motion.yrel * 256.0f);
					__atomic_fetch_add(&mouse_dx_q8, qx, __ATOMIC_RELAXED); __atomic_fetch_add(&mouse_dy_q8, qy, __ATOMIC_RELAXED);
					look_dx_q8 += qx; look_dy_q8 += qy;
				} else {
					int dn = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
					if (e.button.button == SDL_BUTTON_LEFT) { kbm_lmb = dn; if (dn) buttons |= mouse_lmb_bit; else buttons &= ~mouse_lmb_bit; }
					if (e.button.button == SDL_BUTTON_RIGHT) { kbm_rmb = dn; if (dn) buttons |= mouse_rmb_bit; else buttons &= ~mouse_rmb_bit; }
				}
				continue;
			}
			int tx, ty;
			if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_LEFT && mouse_to_touch(e.button.x, e.button.y, 0, &tx, &ty)) { touch_x = tx; touch_y = ty; touch_down = 1; hold_down(&hold_mouse[0]); }   /* (a click on the bars touches nothing) */
			if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_LEFT && hold_release(&hold_mouse[0])) touch_down = 0;
			if (e.type == SDL_EVENT_MOUSE_MOTION && touch_down && mouse_to_touch(e.motion.x, e.motion.y, 1, &tx, &ty)) { touch_x = tx; touch_y = ty; }
			/* the right button: the rear panel, at the same place on the picture (the rear panel's
			 * coordinates face the same way as the front's; it's shorter, so y clamps to its rows) */
			if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button == SDL_BUTTON_RIGHT && mouse_to_touch(e.button.x, e.button.y, 0, &tx, &ty)) { mouse_rear_x = tx; mouse_rear_y = clampi(ty, REAR_Y0, REAR_Y1); mouse_rear_down = 1; hold_down(&hold_mouse[1]); }
			if (e.type == SDL_EVENT_MOUSE_BUTTON_UP && e.button.button == SDL_BUTTON_RIGHT && hold_release(&hold_mouse[1])) mouse_rear_down = 0;
			if (e.type == SDL_EVENT_MOUSE_MOTION && mouse_rear_down && mouse_to_touch(e.motion.x, e.motion.y, 1, &tx, &ty)) { mouse_rear_x = tx; mouse_rear_y = clampi(ty, REAR_Y0, REAR_Y1); }
			if (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && e.gaxis.axis < 4) { pad_raw[e.gaxis.axis] = e.gaxis.value; pad_sticks(e.gaxis.axis / 2); }
		}
		{	/* keyboard + mouse, once a loop: which scheme, the capture, WASD as the left stick, the look's stand-in */
			static uint64_t last; uint64_t t = now_us(); double dt = last ? (t - last) / 1e6 : 0; last = t;
			if (dt > 0.1) dt = 0.1;
			static int loaded; if (!loaded) { loaded = 1; kb_reload(); }
			char mb[8]; const char *mode = settings_str("input_mode", "auto", mb, sizeof mb);
			int on = !strcmp(mode, "kbm") ? 1 : !strcmp(mode, "pad") ? 0 : kbm_auto;
			const int pstv = display_pstv_active();   /* the PS TV layout is a controller's only: no keyboard-and-mouse scheme, no capture */
			if (on && pstv) { kbm_used(); on = 0; }
			static int said;
			if (on != kbm_on) { extern uint64_t display_frames(void); fprintf(stderr, "    input: %s (%s%s, frame %llu)\n", on ? "keyboard and mouse" : "the controller", strcmp(mode, "auto") ? "Play with: " : "", strcmp(mode, "auto") ? mode : kbm_why[0] ? kbm_why : "start", (unsigned long long)display_frames()); }
			if (on && !kbm_on && !said && settings_int("mouse_look", 1)) { said = 1; overlay_toast_titled("Keyboard & mouse", "The mouse looks and aims -- hold [Alt] for the cursor\nControls: [F10]", 6.0); }
			kbm_on = on;
			int want = (on || (window_raw_look() && !pstv)) && settings_int("mouse_look", 1) && !overlay_is_open() && !overlay_dialog_active() && win && (SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS) && !(SDL_GetModState() & SDL_KMOD_ALT);
			/* SDL's own state, not just ours: the system can drop the capture behind our back (a focus change as
			 * the window opens, say) and rel_on then claimed a capture that wasn't there -- the pointer showed,
			 * left the window and stopped tracking at its edge. Re-applied whenever the two disagree. */
			if (win && want && rel_on && !SDL_GetWindowRelativeMouseMode(win)) {
				static int said; if (!said++) fprintf(stderr, "mouse: the capture was lost -- re-applied\n");
				SDL_SetWindowRelativeMouseMode(win, true); rel_since_us = now_us();
			}
			/* RECOMP_MOUSE_DIAG=1: once a second, the capture as we, SDL and the system see it -- for a capture
			 * that holds in one game and not another (the pointer stopping at the window's edge) */
			{
				static int diag = -1; if (diag < 0) diag = getenv("RECOMP_MOUSE_DIAG") != 0;
				static uint64_t last;
				if (diag && win && now_us() - last > 1000000) {
					last = now_us();
					float gx, gy, wx, wy; SDL_GetGlobalMouseState(&gx, &gy); SDL_GetMouseState(&wx, &wy);
					int px, py, ww, wh; SDL_GetWindowPosition(win, &px, &py); SDL_GetWindowSize(win, &ww, &wh);
					fprintf(stderr, "mouse: want %d rel_on %d sdl_rel %d kbm %d raw %d focus %d fullscreen %d | global %.0f,%.0f in-window %.0f,%.0f | window %d,%d %dx%d | pending %d,%d\n",
						want, rel_on, SDL_GetWindowRelativeMouseMode(win), on, window_raw_look(), !!(SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS),
						!!(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN), gx, gy, wx, wy, px, py, ww, wh,
						__atomic_load_n(&mouse_dx_q8, __ATOMIC_RELAXED) / 256, __atomic_load_n(&mouse_dy_q8, __ATOMIC_RELAXED) / 256);
				}
			}
			if (want != rel_on && win) {
				if (!SDL_SetWindowRelativeMouseMode(win, want) && want) fprintf(stderr, "mouse: capture refused: %s\n", SDL_GetError());
				if (want) { touch_down = mouse_rear_down = 0; rel_since_us = now_us(); }   /* (the capture's first motion can carry the pointer's jump to the centre: dropped) */
				if (!want) { if (gesture_drag) { gesture_drag = 0; touch_down = 0; } if (twist_drag) { twist_drag = 0; twist_down = twist_pad; } if (kbm_lmb) buttons &= ~mouse_lmb_bit; if (kbm_rmb) buttons &= ~mouse_rmb_bit; kbm_lmb = kbm_rmb = 0; __atomic_store_n(&mouse_dx_q8, 0, __ATOMIC_RELAXED); __atomic_store_n(&mouse_dy_q8, 0, __ATOMIC_RELAXED); }
				rel_on = want;
			}
#ifdef _WIN32
			/* Windows can drop the pointer's confinement behind relative mode while SDL still reports it on: a quick upward
			 * look then carried the hidden pointer out over the title bar, where it showed, and a click (fire) there started
			 * a window move that held the game still (issue 75). While captured, the pointer is confined to the middle of the
			 * window, and brought back if it's outside anyway */
			if (win && rel_on) {
				static int rw, rh; int ww, wh, px, py; SDL_GetWindowSize(win, &ww, &wh); SDL_GetWindowPosition(win, &px, &py);
				if ((!SDL_GetWindowMouseRect(win) || ww != rw || wh != rh) && ww > 8 && wh > 8) { SDL_Rect r = { ww / 4, wh / 4, ww / 2, wh / 2 }; SDL_SetWindowMouseRect(win, &r); rw = ww; rh = wh; }
				float gx, gy; SDL_GetGlobalMouseState(&gx, &gy);
				if (gx < px || gy < py || gx >= px + ww || gy >= py + wh) {
					static int said; if (!said++) fprintf(stderr, "mouse: the pointer left the window while captured -- brought back\n");
					SDL_SetWindowRelativeMouseMode(win, false); SDL_SetWindowRelativeMouseMode(win, true);
					SDL_WarpMouseInWindow(win, ww * 0.5f, wh * 0.5f); rel_since_us = now_us();
				}
			} else if (win && SDL_GetWindowMouseRect(win)) SDL_SetWindowMouseRect(win, NULL);
#endif
			tilt_section_update();
			if (dt > 0) {   /* the motion sensor's source, and the virtual pad's tilt */
				/* keyboard + mouse, or a pad without a gyro: the virtual pad; a pad with one in hand: its gyro. A change
				 * mid-section glides (motion.c) and the virtual tilt carries on from the angle the game was reading. */
				float roll;
				if (motion_use_virtual(on || !pad_gyro, &roll)) tilt = roll > TILT_MAX ? TILT_MAX : roll < -TILT_MAX ? -TILT_MAX : roll;
				float want = 0;
				if (tilt_section && !overlay_is_open()) {
					if (on) want = (float)(kb_binds[KB_MOVE_RIGHT].held - kb_binds[KB_MOVE_LEFT].held) * TILT_MAX;   /* A / D: eased toward a full tilt while held */
					else if (!pad_gyro) { float sx = (sticks[0] - 127.5f) / 127.5f; if (fabsf(sx) < 0.12f) sx = 0; want = sx * TILT_MAX; }   /* the left stick, analog */
				}
				tilt += (want - tilt) * (float)(1.0 - exp(-dt / (on ? 0.12 : 0.06)));   /* (out of a section: back to level) */
				motion_feed_virtual(tilt, SDL_GetTicksNS());   /* (dropped unless the virtual pad is the source) */
			}
			if (on && !overlay_is_open()) {
				int x = kb_binds[KB_MOVE_RIGHT].held - kb_binds[KB_MOVE_LEFT].held, y = kb_binds[KB_MOVE_DOWN].held - kb_binds[KB_MOVE_UP].held;
				float k = x && y ? 0.7071f : 1.0f;
				sticks[0] = (uint8_t)lroundf(127.5f + x * k * 127.5f); sticks[1] = (uint8_t)lroundf(127.5f + y * k * 127.5f);
				/* the look's stand-in: no raw-look hook has taken the motion lately -- counts per second
				 * as a right-stick deflection (about 900 counts/s full tilt at sensitivity 1), eased over ~8 ms */
				static float vx, vy;
				int raw = t - raw_taken_us < 300000;
				float tx = 0, ty = 0;
				if (rel_on && !raw && dt > 0) {
					float g = window_mouse_sens() / 900.0f / (float)dt;
					tx = look_dx_q8 / 256.0f * g; ty = look_dy_q8 / 256.0f * g * (window_mouse_invert() ? -1.0f : 1.0f);
					tx = tx > 1 ? 1 : tx < -1 ? -1 : tx; ty = ty > 1 ? 1 : ty < -1 ? -1 : ty;
				} else if (rel_on && raw) {
					/* a raw-look hook has the motion: only a nudge just past the game's dead zone on a frame the
					 * mouse moved, so a camera update the game runs only while the stick is deflected still runs
					 * (Uncharted's uc_camera_yaw, hooks.c) -- the turn itself is the hook's. Here, before the
					 * game's pad read: a nudge written after it (an IHOOK past the read) is overwritten unseen. */
					const float n = 0.0f;   /* (off: the hook sets the game's own "stick deflected" flag itself -- hooks.c uc_pad_nudge) */
					tx = look_dx_q8 > 0 ? n : look_dx_q8 < 0 ? -n : 0;
					ty = (look_dy_q8 > 0 ? n : look_dy_q8 < 0 ? -n : 0) * (window_mouse_invert() ? -1.0f : 1.0f);
				}
				look_dx_q8 = look_dy_q8 = 0;
				float a = dt > 0 ? (float)(dt / 0.008) : 1; if (a > 1) a = 1;   /* (eased over ~8 ms: one display frame's jitter, no more) */
				vx += (tx - vx) * a; vy += (ty - vy) * a;
				/* past the game's own radial dead zone: a slow mouse is a small deflection, which the stick
				 * curve would swallow -- start the motion at the dead zone's edge ("mouse_deadzone", the
				 * fraction of full tilt the game ignores; RECOMP_MOUSE_DEADZONE from a game's conf) */
				float ox = vx, oy = vy, m = sqrtf(vx * vx + vy * vy);
				if (m > 0.002f) {
					static float dz = -1; if (dz < 0) { const char *e = getenv("RECOMP_MOUSE_DEADZONE"); dz = (float)settings_float("mouse_deadzone", e ? atof(e) : 0.2); }
					float m2 = dz + m * (1 - dz); if (m2 > 1) m2 = 1;
					ox = vx * m2 / m; oy = vy * m2 / m;
				} else ox = oy = 0;
				sticks[2] = (uint8_t)lroundf(127.5f + ox * 127.5f); sticks[3] = (uint8_t)lroundf(127.5f + oy * 127.5f);
			}
		}
		{	/* a gesture window: a right-stick flick swipes (see flick_down) */
			static int armed = 1; static uint64_t t0; static float fx, fy;
			if (pad && gesture_wanted() && !cur_mode && !touchpad_active() && !overlay_is_open()) {
				float ax = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTX) / 32767.f, ay = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHTY) / 32767.f, mag = sqrtf(ax * ax + ay * ay);
				if (!flick_down && armed && mag > 0.6f) { flick_down = 1; armed = 0; t0 = now_us(); fx = ax / mag; fy = ay / mag; flick_x = 960; flick_y = 544; fprintf(stderr, "    touch swipe: right-stick flick %.2f,%.2f\n", fx, fy); }
				if (mag < 0.3f) armed = 1;
			}
			if (flick_down) {
				double q = (now_us() - t0) / 80000.0;
				if (q >= 1.25) flick_down = 0;   /* (held at the end a moment, then lifted) */
				else { if (q > 1) q = 1; flick_x = clampi(960 + (int)lround(fx * 450 * q), 0, 1919); flick_y = clampi(544 + (int)lround(fy * 450 * q), 0, 1087); }
			}
		}
		{	/* a twist (see window_touch_twist_hint): the sticks are two thumbs on the wheel -- a finger 400 points out from the
			 * centre at full tilt, at the centre inside a 0.15 deadzone (a stick at rest jittering the line would creep the
			 * valve: it takes the turns its way and drops the others); down past 0.35 on either stick, up below 0.2 on both */
			const int w = twist_wanted() && !overlay_is_open();
			if (!w) { twist_drag = 0; twist_pad = 0; }
			else if (pad && !cur_mode && !touchpad_active() && !twist_drag) {
				float v[2][2], mx = 0;
				for (int st = 0; st < 2; st++) {
					float ax = SDL_GetGamepadAxis(pad, st ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX) / 32767.f;
					float ay = SDL_GetGamepadAxis(pad, st ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY) / 32767.f;
					float m = sqrtf(ax * ax + ay * ay); if (m > mx) mx = m;
					if (m < 0.15f) ax = ay = 0; else if (m > 1) { ax /= m; ay /= m; }
					v[st][0] = ax; v[st][1] = ay;
				}
				if (!twist_pad && mx > 0.35f) { twist_pad = 1; fprintf(stderr, "    touch twist: grip (sticks)\n"); }
				else if (twist_pad && mx < 0.2f) { twist_pad = 0; fprintf(stderr, "    touch twist: let go (sticks)\n"); }
				if (twist_pad) for (int i = 0; i < 2; i++) { twist_x[i] = clampi(960 + (int)lroundf(v[i][0] * 400), 0, 1919); twist_y[i] = clampi(544 + (int)lroundf(v[i][1] * 400), 0, 1087); }
			} else twist_pad = 0;
			twist_down = twist_pad || twist_drag;
			static int was, shown;   /* the prompt, the first few valves of a session */
			if (w && !was && shown < 3) { shown++; overlay_toast_titled("Two-finger turn", kbm_on ? "Hold the left button and drag down / up" : "Push both sticks out and roll them", 4.0); }
			if (!w && was) fprintf(stderr, "    touch twist: the game stopped asking for it\n");
			was = w;
		}
		{	/* "Compiling shaders": the game waiting on shader or pipeline builds -- one wait past 300 ms, or over 150 ms of the
			 * last half second in waits (a level's first load: hundreds of ~50 ms ones) -- or a big batch building in the
			 * background for over a second: a badge instead of an unexplained freeze or pop-in */
			extern void gfx_gpu_build_status(double *wait_ms, double *total_ms, int *inflight);
			double wait_ms, total_ms; int inflight; gfx_gpu_build_status(&wait_ms, &total_ms, &inflight);
			static uint64_t busy_since, win_t; static double win_total; const uint64_t t = now_us();
			if (inflight < 16) busy_since = 0; else if (!busy_since) busy_since = t;
			static int burst; if (t - win_t >= 500000) { burst = total_ms - win_total > 150; win_t = t; win_total = total_ms; }
			if (wait_ms > 300 || burst || (busy_since && t - busy_since > 1000000))
				overlay_toast_titled("Compiling shaders", "Building this area's graphics for the first time", 0.6);
		}
		{	/* the bumper cursor: either stick moves it (both add up), full deflection crossing the panel's
			 * width in about 1.3 s times the "touch_cursor_speed" setting; a small deadzone each keeps it still at rest */
			static uint64_t last; uint64_t t = now_us(); double dt = last ? (t - last) / 1e6 : 0; last = t;
			if (dt > 0.1) dt = 0.1;
			if (cur_mode && pad && !overlay_is_open()) {
				int port = cur_mode - 1;
				const int free_drag = book_controls();
				const int strip = port && !free_drag;
				float vx = 0, vy = 0, sv[2][2] = {{0, 0}, {0, 0}};   /* sv: each stick's own vector, past its deadzone */
				for (int st = cursor_lock ? 1 : 0; st < 2; st++) {   /* locked cursor leaves movement free */
					float ax = SDL_GetGamepadAxis(pad, st ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX) / 32767.f;
					float ay = SDL_GetGamepadAxis(pad, st ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY) / 32767.f;
					float mag = sqrtf(ax * ax + ay * ay);
					if (mag > 0.12f) {
						float k = free_drag && !port ? book_cursor_gain(mag, t) : (mag - 0.12f) / (0.88f * mag);
						sv[st][0] = ax * k; sv[st][1] = ay * k; vx += ax * k; vy += ay * k; if (st) cur_used_r = 1; else cur_used_l = 1; }   /* rescaled past the deadzone */
				}
				if (free_drag && !port) {
                    /* The puzzle tracks a single contact. Do not add the idle
                     * stick's drift or split the finger when changing hands. */
                    int stick = book_cursor_stick(sv);
                    vx = sv[stick][0]; vy = sv[stick][1];
                } else if (!cur2_on && cur_used_l && cur_used_r && !touchpad_active()) {   /* both sticks in this hold: the second cursor splits off the first */
					cur2_on = 1; cur2_x[port] = cur_x[port]; cur2_y[port] = cur_y[port];
				}
				if (cur2_on) {   /* two cursors: the left stick steers the first, the right the second, free steering (no straight-line drawing) */
					if (!touchpad_active()) {
						const double v = 1500.0 * settings_float("touch_cursor_speed", 1.0) * dt;
						cur_x[port] = clampi(cur_x[port] + (int)lround(sv[0][0] * v), 0, 1919); cur_y[port] = clampi(cur_y[port] + (int)lround(sv[0][1] * v), strip ? REAR_Y0 : 0, strip ? REAR_Y1 : 1087);
						cur2_x[port] = clampi(cur2_x[port] + (int)lround(sv[1][0] * v), 0, 1919); cur2_y[port] = clampi(cur2_y[port] + (int)lround(sv[1][1] * v), strip ? REAR_Y0 : 0, strip ? REAR_Y1 : 1087);
					}
					vx = vy = 0;   /* (the one-cursor path below moves nothing) */
				}
				float vm = sqrtf(vx * vx + vy * vy); if (vm > 1) { vx /= vm; vy /= vm; }   /* both sticks together: no faster than one at full tilt */
				/* drawing (Cross held: the touch is down), the cursor goes in straight lines along
				 * "touch_cursor_draw_directions" (16) directions: it turns when the stick has pointed into another
				 * sector for 40 ms, so a swing through the directions between is a clean corner, and a stick let
				 * back to centre turns at once. A stick steers a cursor in curves -- rounded corners, overshoot,
				 * wobble -- and drawn shapes are judged on shape alone (Uncharted's "$1" matcher: stick-traced
				 * Z's and loops scored 0.48-0.62 where a mouse's scored 0.76, 2026-10-13); straight strokes with
				 * sharp corners are what a finger draws. 0: free steering while drawing too. Aiming (Cross up)
				 * stays free either way. Fractions of a point carry over between frames, so a line at 22.5
				 * degrees stays one at any speed. */
				static int draw_dir = -1, pend_dir = -1; static double pend_t, carry_x, carry_y;
				/* Puzzle pieces and Karma targets follow the stick at any angle. */
				int ndir = free_drag && !port ? 0 : settings_int("touch_cursor_draw_directions", free_drag ? 0 : 16);
				if (!cur_down || !(vx || vy)) { draw_dir = pend_dir = -1; }
				/* Preserve fractional movement while aiming too, particularly at high refresh rates. */
				if (free_drag ? !(vx || vy) : !cur_down) carry_x = carry_y = 0;
				if ((vx || vy) && !touchpad_active()) {
					double v = 1500.0 * settings_float("touch_cursor_speed", 1.0) * dt, mx = vx, my = vy;
					if (cur_down && ndir >= 4) {
						double step = 2 * M_PI / ndir, mag = sqrt((double)vx * vx + (double)vy * vy);
						int sec = (int)lround(atan2(vy, vx) / step); sec = ((sec % ndir) + ndir) % ndir;
						if (draw_dir < 0) draw_dir = sec;
						if (sec == draw_dir) pend_dir = -1;
						else { if (sec != pend_dir) { pend_dir = sec; pend_t = 0; } pend_t += dt; if (pend_t >= 0.04) { draw_dir = sec; pend_dir = -1; } }
						mx = cos(draw_dir * step) * mag; my = sin(draw_dir * step) * mag;
					}
					double nx = mx * v + carry_x, ny = my * v + carry_y;
					int ix = (int)lround(nx), iy = (int)lround(ny);
					if (free_drag || cur_down) { carry_x = nx - ix; carry_y = ny - iy; }
					cur_x[port] = clampi(cur_x[port] + ix, 0, 1919);
					cur_y[port] = clampi(cur_y[port] + iy, strip ? REAR_Y0 : 0, strip ? REAR_Y1 : 1087);
				}
			}
		}
		{	/* the menu just closed (any way: F10, Escape, a pad combo, its Resume button): the sticks moved
			 * while it had the events -- a stick let go with the menu up would otherwise stay deflected */
			static int was_open; int open = overlay_is_open() || overlay_dialog_active();   /* (the save dialog too) */
			if (open && !was_open) { target_button = 0; window_book_release_target(); __atomic_store_n(&book_camera_keys, 0, __ATOMIC_RELAXED); buttons = 0; touch_down = 0; gamepad_touch_release(); for (int i = 0; i < KB_N; i++) kb_binds[i].held = 0; }   /* let go of what was held as it opened */
			if (was_open && !open) {
				kb_reload();   /* (the Controls page may have rebound keys) */
				for (int i = 0; i < 4; i++) pad_raw[i] = pad ? SDL_GetGamepadAxis(pad, (SDL_GamepadAxis)i) : 0;
				pad_sticks(-1);
				pad_resync(pad);   /* and L and R: one held through the menu sends no new event (the other pair, held through, waits for a new press) */
			}
			was_open = open;
		}
		if (book_controls()) { book_target_hold(); book_poll_look(pad); }
		if (overlay_wants_quit()) { extern void host_summary(const char *why); extern void gfx_gpu_quit(void); host_summary("window closed"); gfx_gpu_quit(); _exit(0); }
		if (overlay_wants_capture()) { extern void gfxcap_request(void); gfxcap_request(); fprintf(stderr, "capture requested (overlay)\n"); }


		if (!gpu) { SDL_Delay(1); continue; }
		if (overlay_game_paused()) { extern void gfx_shader_prep_tick(void); gfx_shader_prep_tick(); }   /* (a paused game doesn't present: the shader warm-up steps on from here, its prep card's too) */
		if (self_paced) {   /* no vsync wait paces this loop: a present once the game has a new frame, else once a refresh (menus, the overlay); spinning presented ~1200 times a second and slowed the game */
			const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
			const uint64_t period = (uint64_t)(1e6 / (dm && dm->refresh_rate > 1 ? dm->refresh_rate : 60.0f));
			while (!__atomic_load_n(&gnew, __ATOMIC_ACQUIRE) && !__atomic_load_n(&new_frame, __ATOMIC_ACQUIRE) && present_waiting(&pacing, now_us(), period)) SDL_DelayPrecise(250000);
			pacing.start = now_us();
		}
		{	/* frame generation shows a made frame on a refresh of its own: with mailbox (Vulkan's default, self-paced above) this
			 * loop's timer drifts against the display's refresh and the made frames would land two in one refresh or none.
			 * Vsync while it is on (unless RECOMP_PRESENT_MODE asked for a mode); the start's mode again when it is off */
			static int fg_vsync = 0; int want = base_pm != SDL_GPU_PRESENTMODE_VSYNC && fg_wanted();
			if (want != fg_vsync) {
				extern void gfx_lock_enter(void), gfx_lock_leave(void);
				gfx_lock_enter();
				if (SDL_SetGPUSwapchainParameters(gpu, win, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, want ? SDL_GPU_PRESENTMODE_VSYNC : base_pm)) { self_paced = !want; fg_vsync = want; }
				else fg_vsync = want;   /* (refused: leave it, don't retry every refresh) */
				gfx_lock_leave();
				fprintf(stderr, "    window: present mode %s (frame generation %s)\n", self_paced ? "mailbox" : "vsync", want ? "on" : "off");
			}
		}
		uint64_t t_blit0 = now_us();
		SDL_GPUCommandBuffer *cmd = SDL_AcquireGPUCommandBuffer(gpu);
		if (!cmd) continue;
		uint64_t t_blit1 = now_us();   /* the swapchain wait below is vsync, not a cost metrics.c should count */
		/* this loop's frame two submits back is finished before SDL's acquire below looks at its own
		 * in-flight fence (SDL allows two frames in flight: that fence is this frame's or an older one):
		 * a locked poll of this loop's own fence for it, then the sweep that retires it from SDL's
		 * submitted list -- in SDL 3.4.16 the acquire reads, waits on and releases that fence unlocked,
		 * racing every other thread's submit, and then blocks for vsync, so it can't run under the
		 * host's lock itself; see gpulock.h. The pacing is what it was: the acquire's wait finds the
		 * fence done and blocks only in nextDrawable, for vsync, as before. */
		static SDL_GPUFence *frame_fence[3]; static int frame_fi;
		{ int k = (frame_fi + 3 - frames_in_flight) % 3;   /* the submit SDL's acquire will look at: frames_in_flight back */
		  if (frame_fence[k]) { SDL_WaitForGPUFences(gpu, true, &frame_fence[k], 1); SDL_ReleaseGPUFence(gpu, frame_fence[k]); frame_fence[k] = 0; } }
		/* this loop's SDL_GPU calls under the renderer's lock (gfx_dispatch.c), with Vulkan: SDL's Vulkan backend (3.4.16) isn't
		 * safe against this thread recording and submitting while the renderer creates, records and submits on others. With
		 * GPU transfers and snapshots on (gfx_gpu.c), which make and copy more each frame, Killzone crashed inside SDL in this
		 * thread's submit, or jumped into garbage, in 3 of 4 windowed runs; under the lock, none in 7+ (2026-10-26). Even mailbox
		 * can block acquiring a drawable. Use the same fence and unlocked wait as vsync.
		 * RECOMP_WINDOW_LOCK=0|1 picks */
		extern void gfx_lock_enter(void), gfx_lock_leave(void);
		static int wlock = -1; if (wlock < 0) { const char *e = getenv("RECOMP_WINDOW_LOCK"), *dv = SDL_GetGPUDeviceDriver(gpu); wlock = e && *e ? *e != '0' : dv && !strcmp(dv, "vulkan"); }
		uint64_t fence_end = now_us();
		if (wlock) gfx_lock_enter();
		uint64_t sweep_start = now_us();
		gpu_sweep(gpu);
		uint64_t sweep_end = now_us();
		if (wlock) gfx_lock_leave();
		SDL_GPUTexture *swap = 0;
		uint32_t ww = 0, wh = 0;
		uint64_t acquire_start = now_us();
		int got_swap = SDL_WaitAndAcquireGPUSwapchainTexture(cmd, win, &swap, &ww, &wh);
		uint64_t t_blit2 = now_us();
		if (wlock) gfx_lock_enter();
		uint64_t locked_at = now_us();
		if (got_swap && ww && wh) { win_pw = ww; win_ph = wh; }
		if (got_swap && swap && overlay_fmt == SDL_GPU_TEXTUREFORMAT_INVALID) {
			overlay_fmt = SDL_GetGPUSwapchainTextureFormat(gpu, win);
			if (overlay_fmt != SDL_GPU_TEXTUREFORMAT_INVALID) overlay_init(gpu, win, overlay_fmt);
		}
		/* the frame to show, picked after the drawable wait: whatever the game flipped while this loop
		 * waited for vsync goes out now, not a refresh later */
		pthread_mutex_lock(&lock);
		int have_frame = new_frame;
		uint32_t pw = fw, ph = fh;
		SDL_GPUTransferBuffer *up_xfer = 0;
		int fresh = 0;   /* a new game frame this refresh (frame generation's cadence) */
		if (gnew) { gshow = gidx; gnew = 0; fresh = 1; }
		SDL_GPUTexture *gsrc = gshow >= 0 ? gtex[gshow] : 0; uint32_t gw = gshow >= 0 ? gtw[gshow] : 0, gh = gshow >= 0 ? gth[gshow] : 0, gl = gshow >= 0 ? gtl[gshow] : 1;
		SDL_GPUTexture *gmvs = gshow >= 0 && ghv[gshow] ? gmv[gshow] : 0; uint32_t gmvw2 = gshow >= 0 ? gmw[gshow] : 0, gmvh2 = gshow >= 0 ? gmh[gshow] : 0;   /* (its motion: frame_gen) */
		if (have_frame && gpu && ensure_src_texture(pw, ph)) {
			void *dst = SDL_MapGPUTransferBuffer(gpu, xfer, true);
			/* the overlay goes on AFTER the game frame, into this upload copy -- never into
			 * `frame` itself (the software path's next guest-memory read overwrites it fresh
			 * anyway) and nowhere near guest memory, so RECOMP_SHOT (read straight from guest
			 * memory, elsewhere) never sees it */
			if (dst) { memcpy(dst, frame, 4 * pw * ph); if (!(overlay_draws_hud() && !osd_cpu())) metrics_osd_composite((uint8_t *)dst, pw, pw, ph); SDL_UnmapGPUTransferBuffer(gpu, xfer); up_xfer = xfer; }   /* (the ImGui HUD draws the overlay below otherwise) */
			new_frame = 0;
		}
		pthread_mutex_unlock(&lock);
		if (up_xfer) {
			SDL_GPUCopyPass *cp = SDL_BeginGPUCopyPass(cmd);
			SDL_GPUTextureTransferInfo src = { .transfer_buffer = up_xfer, .pixels_per_row = pw, .rows_per_layer = ph };
			SDL_GPUTextureRegion dst = { .texture = src_tex, .w = pw, .h = ph, .d = 1 };
			SDL_UploadToGPUTexture(cp, &src, &dst, true);
			SDL_EndGPUCopyPass(cp);
		}
		if (got_swap && swap && gsrc) gsrc = frame_gen(cmd, gsrc, gw, gh, gl, fresh, gmvs, gmvw2, gmvh2);
		if (got_swap && swap && (gsrc || src_tex)) {
			/* the 960x544-aspect frame inside the (resizable) window, in whichever aspect mode the
			 * overlay's Display page picked (present_rect, above: fit/stretch/fill) */
			uint32_t sw = gsrc ? gw : stw, sh = gsrc ? gh : sth;
			float px, py, pw2, ph2, dx, dy, dw, dh;
			present_rect((float)ww, (float)wh, (float)sw, (float)sh, &px, &py, &pw2, &ph2, &dx, &dy, &dw, &dh);
			/* a frame with mip levels (window_present_gpu): the smallest level still at least the size it is
			 * drawn at, so the last linear step shrinks by under 2x */
			uint32_t lv = 0;
			if (gsrc) while (lv + 1 < gl && ph2 / (float)(2u << lv) >= dh && pw2 / (float)(2u << lv) >= dw) lv++;
			/* FXAA and sharpening (post.c), or else the plain scaled blit */
			extern int post_present(SDL_GPUDevice *, SDL_GPUCommandBuffer *, SDL_GPUTexture *, uint32_t, uint32_t, uint32_t, float, float, float, float, SDL_GPUTexture *, SDL_GPUTextureFormat, float, float, float, float);
			if (!post_present(gpu, cmd, gsrc ? gsrc : src_tex, sw, sh, gsrc ? gl : 1, px, py, pw2, ph2, swap, SDL_GetGPUSwapchainTextureFormat(gpu, win), dx, dy, dw, dh)) {
				SDL_GPUBlitInfo blit = {
					.source = { .texture = gsrc ? gsrc : src_tex, .mip_level = lv, .x = (Uint32)px >> lv, .y = (Uint32)py >> lv, .w = (Uint32)pw2 >> lv, .h = (Uint32)ph2 >> lv },
					.destination = { .texture = swap, .x = (Uint32)dx, .y = (Uint32)dy, .w = (Uint32)dw, .h = (Uint32)dh },
					.load_op = SDL_GPU_LOADOP_CLEAR, .clear_color = { 0, 0, 0, 1 }, .filter = SDL_GPU_FILTER_LINEAR,
				};
				SDL_BlitGPUTexture(cmd, &blit);
			}
			/* the overlay, if open, on top of the frame just blitted -- after it, on the same
			 * swapchain texture, for both the GPU-presented path (gsrc) and the software path
			 * (src_tex): see overlay_frame's own comment on why LOAD, not CLEAR */
			double dt = last_overlay_t ? (double)(t_blit0 - last_overlay_t) / 1e6 : 1.0 / 60.0;
			last_overlay_t = t_blit0;
			/* the free pointer as a touch cursor -- Alt / Option held, or a click under way -- over the picture: the
			 * bumper cursor's ring in its place (the OS arrow hidden, overlay_touch_cursor), blue on the front panel,
			 * orange on the rear (the right button), filled while pressed; over the bars or a menu, the arrow */
			int mt = 0, mtx = 0, mty = 0;
			if (!rel_on && !overlay_is_open() && !overlay_mouse_captured() && ((SDL_GetModState() & SDL_KMOD_ALT) || touch_down || mouse_rear_down)) {
				float px, py; SDL_GetMouseState(&px, &py);
				mt = mouse_to_touch(px, py, 0, &mtx, &mty);
			}
			overlay_touch_cursor(mt);
			overlay_frame(cmd, swap, ww, wh, dt);
			/* the gamepad-touch markers: the bumper cursor, the touchpad's fingers, a right-button rear
			 * touch; the rear panel's rows outlined while rear touch is in play */
			OverlayMark mk[TP_FINGERS + ST_FINGERS + 6]; int nm = 0; float rear[4] = {0, 0, 0, 0};
			if (flick_down) { touch_to_point(flick_x, flick_y, &mk[nm].x, &mk[nm].y); mk[nm].rear = 0; mk[nm].pressed = 1; mk[nm].cursor = 0; nm++; }
			if (twist_down) for (int i = 0; i < 2; i++) { touch_to_point(twist_x[i], twist_y[i], &mk[nm].x, &mk[nm].y); mk[nm].rear = 0; mk[nm].pressed = 1; mk[nm].cursor = 0; nm++; }
			if (cur_mode) { touch_to_point(cur_x[cur_mode - 1], cur_y[cur_mode - 1], &mk[nm].x, &mk[nm].y); mk[nm].rear = cur_mode == 2; mk[nm].pressed = cur_down; mk[nm].cursor = 1; nm++; }
			if (cur_mode && cur2_on) { touch_to_point(cur2_x[cur_mode - 1], cur2_y[cur_mode - 1], &mk[nm].x, &mk[nm].y); mk[nm].rear = cur_mode == 2; mk[nm].pressed = cur_down; mk[nm].cursor = 1; nm++; }
			for (int i = 0; i < TP_FINGERS; i++) if (tp_down[i]) { touch_to_point(tp_x[i], tp_y[i], &mk[nm].x, &mk[nm].y); mk[nm].rear = tp_port[i]; mk[nm].pressed = 1; mk[nm].cursor = 0; nm++; }
			for (int i = 0; i < ST_FINGERS; i++) if (st_down[i] && st_port[i]) { touch_to_point(st_x[i], st_y[i], &mk[nm].x, &mk[nm].y); mk[nm].rear = 1; mk[nm].pressed = 1; mk[nm].cursor = 0; nm++; }   /* (a rear touch from the screen: the finger isn't where it lands) */
			if (mt) { touch_to_point(mtx, mouse_rear_down ? clampi(mty, REAR_Y0, REAR_Y1) : mty, &mk[nm].x, &mk[nm].y); mk[nm].rear = mouse_rear_down; mk[nm].pressed = touch_down || mouse_rear_down; mk[nm].cursor = 1; nm++; }
			else if (mouse_rear_down) { touch_to_point(mouse_rear_x, mouse_rear_y, &mk[nm].x, &mk[nm].y); mk[nm].rear = 1; mk[nm].pressed = 1; mk[nm].cursor = 0; nm++; }
			int rear_in_play = cur_mode == 2 || rb_held || mouse_rear_down;
			for (int i = 0; i < TP_FINGERS; i++) rear_in_play |= tp_down[i] && tp_port[i];
			for (int i = 0; i < ST_FINGERS; i++) rear_in_play |= st_down[i] && st_port[i];
			if (rear_in_play && !(cur_mode == 2 && book_controls())) { float x0, y0, x1, y1; touch_to_point(0, REAR_Y0, &x0, &y0); touch_to_point(1920, REAR_Y1 + 1, &x1, &y1); rear[0] = x0; rear[1] = y0; rear[2] = x1 - x0; rear[3] = y1 - y0; }
			overlay_marks(cmd, swap, ww, wh, dt, mk, nm, rear);
		}
		int drawable = got_swap && swap;
		uint64_t submit_start = now_us();
		frame_fence[frame_fi] = SDL_SubmitGPUCommandBufferAndAcquireFence(cmd); frame_fi = (frame_fi + 1) % 3;   /* vsync via the swapchain paces this loop; the fence is for the poll above, frames_in_flight on */
		uint64_t submit_end = now_us();
		if (wlock) gfx_lock_leave();
		uint64_t t_blit3 = now_us();
		/* Separate waits for both lock acquisitions from work under the lock.
		 * An empty swapchain (hidden/minimized) is not a displayed frame. */
		uint64_t sweep = sweep_end - sweep_start, acquire = t_blit2 - acquire_start;
		uint64_t record = submit_start - locked_at, submit = submit_end - submit_start;
		if (self_paced && wlock && !overlay_game_paused()) {
			if (present_finished(&pacing, t_blit3, acquire, sweep + record + submit)) {
				static int reports;
				if (reports < 5) {
					++reports;
					fprintf(stderr, "    window: slow present, ms sweep %.2f acquire %.2f record %.2f submit %.2f; pacing duplicate frames\n",
					        sweep / 1e3, acquire / 1e3, record / 1e3, submit / 1e3);
				}
			}
		} else pacing = (PresentPacing){0};
		{
			static unsigned count, updates, drawables;
			static uint64_t fence_us, sweep_us, acquire_us, lock_us, record_us, submit_us;
			#ifdef __APPLE__
            native_feedback(drawable && (fresh || have_frame), fence_end - t_blit1, overlay_game_paused());
#endif
            drawables += drawable;
			updates += drawable && (fresh || have_frame);
			fence_us += fence_end - t_blit1;
			sweep_us += sweep;
			acquire_us += acquire;
			lock_us += (sweep_start - fence_end) + (locked_at - t_blit2);
			record_us += record;
			submit_us += submit;
			if (++count == 120) {
				const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
				extern int gfx_gpu_render_scale(void);
				fprintf(stderr, "    display: %ux%u %.2f Hz, %dx, %d in flight, %u/120 drawables, %u new frames, mean ms fence %.2f sweep %.2f acquire %.2f lock wait %.2f record %.2f submit %.2f\n",
				        ww, wh, mode ? mode->refresh_rate : 0.0, gfx_gpu_render_scale(), frames_in_flight, drawables, updates,
				        fence_us / 120000., sweep_us / 120000., acquire_us / 120000., lock_us / 120000., record_us / 120000., submit_us / 120000.);
				count = updates = drawables = 0;
				fence_us = sweep_us = acquire_us = lock_us = record_us = submit_us = 0;
			}
		}
		{	/* each newly shown GPU frame: the flip -> submit time, plus the compositor and scan-out estimate,
			 * into the automatic A/V sync's picture term (av_video_ms); RECOMP_LATENCY_LOG=1 prints the
			 * terms once a second */
			static int on = -1; if (on < 0) on = getenv("RECOMP_LATENCY_LOG") != 0;
			static int last_shown = -1; static uint64_t sum, n, mx, t_rep; static float refresh_ms = 16.7f; static uint64_t t_mode;
			if (t_blit3 - t_mode > 2000000) {   /* the display's refresh, re-read now and then (the window may move) */
				const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win));
				if (dm && dm->refresh_rate > 1) refresh_ms = 1000.0f / dm->refresh_rate;
				t_mode = t_blit3;
			}
			if (gsrc && gshow >= 0 && gshow != last_shown && gready_us[gshow]) {
				uint64_t d = t_blit3 - gready_us[gshow];
				if (d < 200000) av_video_ms += ((float)d / 1e3f + (1.5f + (float)fg_late) * refresh_ms - av_video_ms) * 0.05f;   /* (+ the refreshes frame generation shows made frames first) */
				sum += d; n++; if (d > mx) mx = d;
				if (on && t_blit3 - t_rep > 1000000) {
					extern float display_frame_period_ms(void);
					fprintf(stderr, "    latency: flip -> submit avg %.1f ms max %.1f ms over %llu frames (frames in flight %d); A/V: flip interval %.1f + after flip %.1f (refresh %.1f) - audio %.1f/%.1f -> delay %d/%d ms\n",
					        sum / 1e3 / (double)n, mx / 1e3, (unsigned long long)n, frames_in_flight, display_frame_period_ms(), av_video_ms, refresh_ms, av_audio_ms[0], av_audio_ms[1], av_applied[0], av_applied[1]);
					sum = n = mx = 0; t_rep = t_blit3;
				}
			}
			last_shown = gshow;
		}
		metrics_window_frame((t_blit1 - t_blit0) + (t_blit3 - t_blit2));   /* upload + blit/submit; (t_blit2 - t_blit1) is the vsync wait, excluded */

		char title[160];
		if (metrics_title(title, sizeof title)) SDL_SetWindowTitle(win, title);
	}
}
