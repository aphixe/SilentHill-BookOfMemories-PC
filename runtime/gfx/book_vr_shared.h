#pragma once

#include <stdint.h>

#define BOOK_VR_WIDTH 960
#define BOOK_VR_HEIGHT 544
#define BOOK_VR_PIXELS (BOOK_VR_WIDTH * BOOK_VR_HEIGHT)
#define BOOK_VR_VERSION 4
#define BOOK_VR_ENV "RECOMP_BOOK_VR_CHANNEL"

typedef struct BookVrFrame {
    uint32_t serial;
    uint32_t has_right_eye;
    uint32_t rgba[BOOK_VR_PIXELS];
    uint32_t right_rgba[BOOK_VR_PIXELS];
} BookVrFrame;

typedef struct BookVrOverlay {
    uint32_t serial;
    uint32_t visible;
    uint32_t linear_color;
    uint32_t rgba[BOOK_VR_PIXELS];
} BookVrOverlay;

/* The named mutex protects the frame and tracking sample. The menu key queue
 * uses an independent single-producer/single-consumer ring. */
typedef struct BookVrShared {
    uint32_t version;
    volatile long alive;
    volatile long menu_open;
    volatile long tracking_applied;
    volatile long eye_separation_tenths_mm;
    volatile long key_read, key_write;
    int32_t keys[32];
    float look[5]; /* yaw, pitch, horizontal, vertical, forward */
    uint64_t look_time;
    BookVrFrame frame;
    BookVrOverlay overlay;
} BookVrShared;
