#ifndef BOOK_BACKPACK_H
#define BOOK_BACKPACK_H

enum {
	BOOK_BAG_NONE, BOOK_BAG_HEALTH, BOOK_BAG_RELOAD, BOOK_BAG_REPAIR,
	BOOK_BAG_WEAPON_1, BOOK_BAG_WEAPON_2, BOOK_BAG_WEAPON_3, BOOK_BAG_WEAPON_4, BOOK_BAG_WEAPON_5,
	BOOK_BAG_TOGGLE, BOOK_BAG_TARGETS
};

/* In the same order as the cells of assets/backpack-glyphs.png. */
static const struct { int input, target; const char *key; } book_bag_bindings[] = {
	{SDL_GAMEPAD_BUTTON_DPAD_UP,    BOOK_BAG_HEALTH,   "book_bag_up"},
	{SDL_GAMEPAD_BUTTON_DPAD_LEFT,  BOOK_BAG_RELOAD,   "book_bag_left"},
	{SDL_GAMEPAD_BUTTON_DPAD_RIGHT, BOOK_BAG_REPAIR,   "book_bag_right"},
	{SDL_GAMEPAD_BUTTON_DPAD_DOWN,  BOOK_BAG_WEAPON_1, "book_bag_down"},
	{SDL_GAMEPAD_BUTTON_WEST,       BOOK_BAG_WEAPON_2, "book_bag_x"},
	{SDL_GAMEPAD_BUTTON_NORTH,      BOOK_BAG_WEAPON_3, "book_bag_y"},
	{SDL_GAMEPAD_BUTTON_SOUTH,      BOOK_BAG_WEAPON_4, "book_bag_a"},
	{SDL_GAMEPAD_BUTTON_EAST,       BOOK_BAG_WEAPON_5, "book_bag_b"},
};
enum { BOOK_BAG_BUTTONS = sizeof book_bag_bindings / sizeof book_bag_bindings[0] };

static const int book_bag_modifiers[] = {
	SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PBI_LTRIG, PBI_RTRIG
};
enum { BOOK_BAG_MODIFIERS = sizeof book_bag_modifiers / sizeof book_bag_modifiers[0] };

static inline int book_bag_modifier(void) {
	int index = settings_int("book_bag_modifier", 0);
	return index >= 0 && index < BOOK_BAG_MODIFIERS ? index : 0;
}

static inline int book_bag_target(int button) {
	int target = settings_int(book_bag_bindings[button].key, book_bag_bindings[button].target);
	return target >= 0 && target < BOOK_BAG_TARGETS ? target : book_bag_bindings[button].target;
}

/* Capacity 1 means only the bag toggle is visible. The starter bag
 * has three supplies, while upgrades add a weapon slot before them. */
static inline int book_bag_slot(int capacity, int target) {
	if (target == BOOK_BAG_TOGGLE) return capacity ? 8 : -1;
	if (capacity < 3) return -1;
	switch (target) {
	case BOOK_BAG_HEALTH: return capacity == 3 ? 1 : 2;
	case BOOK_BAG_RELOAD: return capacity == 3 ? 0 : 1;
	case BOOK_BAG_REPAIR: return capacity == 3 ? 2 : 3;
	case BOOK_BAG_WEAPON_1: return capacity >= 4 ? 0 : -1;
	default: {
		int slot = target - BOOK_BAG_WEAPON_2 + 4;
		return target >= BOOK_BAG_WEAPON_2 && target <= BOOK_BAG_WEAPON_5 && slot < capacity ? slot : -1;
	}
	}
}

#endif
