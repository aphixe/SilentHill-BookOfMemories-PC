#pragma once
/* The menu and render pass share ranges, default values and uniform order.
 * Percentages are stored as displayed. See book_display.frag. */
typedef struct { const char *key, *label, *format; float initial, low, high; } BookControl;
static const BookControl book_display_controls[] = {
	{"book_bloom", "Bloom", "%.0f%%", 35, 0, 150},
	{"book_vignette", "Vignette", "%.0f%%", 38, 0, 100},
	{"book_curve", "Curvature", "%.0f%%", 24, 0, 100},
	{"book_scan", "Scanline strength", "%.0f%%", 24, 0, 100},
	{"book_band", "Band intensity", "%.0f%%", 38, 0, 100},
	{"book_band_width", "Band width", "%.1f%%", 8, 0.5f, 50},
	{"book_glow_radius", "Bloom radius", "%.1f px", 5, 1, 16},
	{"book_lines", "Scanline count", "%.0f", 220, 60, 540},
	{"book_levels", "Shading levels", "%.0f", 9, 3, 24},
	{"book_stroke_width", "Stroke width", "%.1f px", 1, .5f, 4},
	{"book_stroke", "Stroke opacity", "%.0f%%", 48, 0, 100},
	{"book_threshold", "Edge threshold", "%.0f%%", 12, 1, 65},
	{"book_rim", "Rim light", "%.0f%%", 36, 0, 150},
	{"book_rim_width", "Rim width", "%.1f px", 2, .5f, 10},
	{"book_rim_angle", "Light angle", "%.0f deg", 225, 0, 360},
	{"book_saturation", "Saturation", "%.0f%%", 125, 0, 200},
	{"book_band_speed", "Band speed", "%.1f passes/min", 8, 1, 90}
};
