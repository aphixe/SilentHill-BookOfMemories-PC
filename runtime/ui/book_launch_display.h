#ifndef BOOK_LAUNCH_DISPLAY_H
#define BOOK_LAUNCH_DISPLAY_H

#include <stdio.h>
#include <string.h>

#define BOOK_DISPLAY_FILE "display.cfg"

enum { BOOK_DISPLAY_NATIVE, BOOK_DISPLAY_FIRST_CUSTOM };
static const struct {
	const char *name, *label;
	int width, height;
} book_displays[] = {
	{"desktop", "Match native display", 0, 0},
	{"1280x720", "1280 × 720 (windowed)", 1280, 720},
	{"1280x800", "1280 × 800 (16:10)", 1280, 800},
	{"1920x1080", "1920 × 1080 (windowed)", 1920, 1080},
	{"1920x1200", "1920 × 1200 (16:10)", 1920, 1200},
	{"2560x1440", "2560 × 1440 (windowed)", 2560, 1440},
	{"2560x1600", "2560 × 1600 (16:10)", 2560, 1600},
	{"3840x2160", "3840 × 2160 (windowed)", 3840, 2160},
};

#define BOOK_DISPLAY_COUNT ((int)(sizeof book_displays / sizeof book_displays[0]))

static inline int book_display_index(const char *name) {
	for (int i = 0; i < BOOK_DISPLAY_COUNT; i++)
		if (!strcmp(name, book_displays[i].name)) return i;
	return BOOK_DISPLAY_NATIVE;
}

#endif
