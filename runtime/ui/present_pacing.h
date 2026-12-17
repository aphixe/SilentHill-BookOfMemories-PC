#pragma once
#include <stdint.h>

/* A driver cap can consume the entire refresh during submit. Starting the
 * next idle interval at the previous frame start then gives the renderer
 * no turn. New game frames always bypass this idle timer (window.c). */
typedef struct { uint64_t start, slow_end; } PresentPacing;
static inline int present_waiting(const PresentPacing *p, uint64_t now, uint64_t period) {
    /* A 120 Hz idle tick would start another slow submission before a
     * 30 Hz game can finish. Give it a whole game tick for duplicates. */
    if (p->slow_end) return now - p->slow_end < (period < 33334 ? 33334 : period);
    return now - p->start < period;
}
/* The drawable wait is unlocked. The sweep and record/submit sections
 * hold the lock. Count either kind of sustained delay, not time spent
 * waiting for other threads to finish their work. */
static inline int present_finished(PresentPacing *p, uint64_t end, uint64_t acquire, uint64_t held) {
    p->slow_end = (acquire >= 8000 || held >= 8000) ? end : 0;
    return p->slow_end != 0;
}
