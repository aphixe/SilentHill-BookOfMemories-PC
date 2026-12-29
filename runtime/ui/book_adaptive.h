#pragma once
/* One sample per second. Changing scale rebuilds render targets, so require
 * sustained pressure and leave a long recovery interval before trying higher. */
typedef struct { int ceiling, current, slow, fast, cooldown; } BookAdaptive;

static inline int book_scale_sample(BookAdaptive *a, int current, int frames, int late) {
    if (!a->ceiling) return 0;
    if (a->current != current) { a->ceiling = 0; return 0; } /* manual selection */
    if (a->cooldown) { --a->cooldown; return 0; }
    if (frames < 5) { a->slow = a->fast = 0; return 0; }
    a->slow = late * 3 >= frames ? a->slow + 1 : 0;
    a->fast = frames >= 55 && late * 20 < frames ? a->fast + 1 : 0;
    int next = current;
    if (a->slow >= 2 && current > 2) next--;
    if (a->fast >= 30 && current < a->ceiling) next++;
    if (next == current) return 0;
    a->current = next;
    a->slow = a->fast = 0;
    a->cooldown = 4;
    return next;
}
