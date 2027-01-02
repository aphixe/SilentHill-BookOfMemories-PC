#pragma once
#include "book_display.h"

#define BOOK_FOG_ENABLED "book_fog"

enum { BOOK_FOG_DENSITY, BOOK_FOG_NEAR, BOOK_FOG_START, BOOK_FOG_NOISE, BOOK_FOG_SCALE,
       BOOK_FOG_DRIFT, BOOK_FOG_GRAIN, BOOK_FOG_BRIGHTNESS };

static const BookControl book_fog_controls[] = {
    {"book_fog_density", "Density", "%.0f%%", 100, 0, 350},
    {"book_fog_near", "Near mist", "%.0f%%", 50, 0, 100},
    {"book_fog_start", "Start relative to character", "%+.1f", 1.5f, -8, 30},
    {"book_fog_noise", "Fog noise", "%.0f%%", 76, 0, 100},
    {"book_fog_scale", "Cloud size", "%.1f×", 1.2f, 0.3f, 3},
    {"book_fog_drift", "Drift speed", "%.0f%%", 24, 0, 200},
    {"book_fog_grain", "Film grain", "%.0f%%", 45, 0, 100},
    {"book_fog_brightness", "Fog brightness", "%.0f%%", 43, 0, 100},
};

typedef struct {
    float position[3], pitch, yaw, player_depth, projection[2];
} BookFogCamera;

#ifdef __cplusplus
extern "C" {
#endif
int book_fog_supported(void);
int book_fog_tracks_scene(void);
int window_book_fog_camera(BookFogCamera *camera);
void window_book_set_fog_camera(const float *position, const float *rotation, const float *player);
#ifdef __cplusplus
}
#endif

