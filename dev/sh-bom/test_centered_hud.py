"""Exercise the actual Book HUD, presentation and touch functions without a display."""
from pathlib import Path
import os
import subprocess
import tempfile

window = Path("runtime/ui/window.c").read_text(encoding="utf8")
gpu = Path("runtime/gfx/gfx_gpu.c").read_text(encoding="utf8")


def extract(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i)]


source = r"""
#include <assert.h>
#include <stdint.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
enum { ASPECT_FIT, ASPECT_STRETCH, ASPECT_FILL };
static int book_custom, book_custom_layout;
static int window_book_custom_hud(void) { return 0; }
static int book_read_layout(void) { return 0; }
static int aspect_mode, mode = -1, tall = 1;
static int shortcuts=-1;
static int settings_int(const char *key, int fallback) {
    if (!strcmp(key,"book_backpack_shortcuts")) return shortcuts<0 ? fallback : shortcuts;
    assert(!strcmp(key, "book_hud_16_10"));
    return mode < 0 ? fallback : mode;
}
static uint64_t display_frames(void) { return 100; }
static int book_output_wide = 1;
static int book_controls(void) { return 1; }
static const char *ratio_override;
static void aspect_ratio_setting(char *out, const char *fallback) {
    strcpy(out, ratio_override ? ratio_override : tall ? fallback : "native");
}
static float window_aspect_widen(void) { return 1; }
static int overlay_is_open(void) { return 0; }
static int overlay_dialog_active(void) { return 0; }
"""
source += extract(window, "float window_book_vertical_projection(void) {", "/* Only copy camera-relative coordinates")
source += extract(window, "static int book_in_play(", "int window_book_custom_hud(")
source += extract(gpu, "static float book_hud_y =", "static void hud_note_present(")
source += "static int display_pstv_active(void) {return 0;}\n"
source += extract(window, "void window_book_bag_drawn(", "static int book_in_play(")
source += extract(window, "static int book_bag_slots(", "/* Guest touch coordinates.")
source += r"""
static void check_rect(int width, int height, int top) {
    float sx, sy, sw, sh, x, y, w, h;
    present_rect(width, height, 960, 544, &sx,&sy,&sw,&sh,&x,&y,&w,&h);
    assert(fabsf(x)<.01f && fabsf(y-top)<.01f);
    assert(fabsf(w-width)<.01f && fabsf(h-height+2*top)<.01f);
    assert(!sx && !sy && sw==960 && sh==544);
}
int main(void) {
    book_view_frame=99;
    book_bag_quad((float[]){.802f,1.058f,-1.063f,-.611f});
    assert(book_bag_capacity(book_bag_mask)==1);
    book_bag_quad((float[]){.424f,.554f,-.943f,-.701f});
    book_bag_quad((float[]){.566f,.696f,-.943f,-.700f});
    book_bag_quad((float[]){.708f,.838f,-.944f,-.702f});
    assert(book_bag_capacity(book_bag_mask)==3);
    shortcuts=0;
    window_book_bag_drawn(1);
    assert(!book_bag_slots());
    window_book_bag_drawn(3);
    assert(!book_bag_slots());
    shortcuts=-1;
    assert(book_bag_slots()==3);
    book_view_frame=0;
    assert(!book_bag_slots());
    book_view_frame=99;
    book_bag_quad((float[]){.255f,.393f,-.969f,-.727f});
    for (unsigned n=4;n<=8;n++) {
        if (n>4) {
            float x=.708f-.15f*(n-5);
            book_bag_quad((float[]){x,x+.137f,-.703f,-.461f});
        }
        assert(book_bag_capacity(book_bag_mask)==n);
        assert(!book_bag_capacity(book_bag_mask&255));
        window_book_bag_drawn(n);
        assert(book_bag_slots()==(int)n);
        shortcuts=0;
        assert(!book_bag_slots());
        shortcuts=1;
        assert(book_bag_slots()==(int)n);
    }
    book_bag_frame=(96ULL<<4)|8;
    assert(!book_bag_slots());
    for (int k=2; k<=4; k++) {
        book_view_frame=0;
        check_rect(640*k,400*k,20*k);
        assert(window_book_hud_projection()==1);
        book_view_frame=99;
        check_rect(640*k,400*k,0);
        gfx_gpu_book_hud_scale(window_book_hud_projection());
        assert(book_hud_centered && book_hud_y==.9f);
        for(int y=0; y<1088; ++y) {
            int shown=(int)roundf(544.f+(y-544.f)*.9f);
            assert(abs(gfx_gpu_book_hud_touch_y(1600,shown)-y)<=1);
        }
    }
    // A paused world still has a live backpack. Keep the room at 800
    // and the HUD centered, without enabling shortcuts during the pause.
    book_view_frame=42;
    window_book_bag_drawn(5);
    check_rect(1280,800,0);
    assert(window_book_hud_projection()==.9f && !book_bag_slots());
    window_book_bag_drawn(1);
    check_rect(1920,1200,0);
    mode=1;
    assert(window_book_hud_projection()==window_book_vertical_projection());
    mode=2;
    book_bag_frame=(97ULL<<4)|5;
    check_rect(1280,800,40);
    assert(window_book_hud_projection()==1);
    window_book_page(256);
    check_rect(1280,800,0);
    window_book_page(0);
    book_view_frame=99;
    mode=1;
    gfx_gpu_book_hud_scale(window_book_hud_projection());
    assert(!book_hud_centered && book_hud_y==window_book_vertical_projection());
    mode=0;
    assert(window_book_hud_projection()==1);
    ratio_override="16:9";
    for(int camera=0; camera<=1; camera++) {
        book_view_frame=camera ? 99 : 0;
        check_rect(1280,800,40);
        check_rect(1280,720,0);
        check_rect(1920,1080,0);
        assert(window_book_hud_projection()==1 && !book_center_menu());
    }
    book_output_wide=0;
    ratio_override="16:10";
    check_rect(1280,800,0);
    ratio_override=NULL;
    tall=0; mode=2;
    assert(fabsf(picture_aspect()-960.f/544.f)<.00001f);
    assert(window_book_hud_projection()==1 && !book_center_menu());
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "hud.exe"
    subprocess.run([os.getenv("CC", "gcc"), "-std=c11", "-x", "c", "-", "-o", exe, "-lm"],
                   input=source, text=True, check=True)
    subprocess.run([exe], check=True)
print("HUD layout, menu bounds and touch round trips passed")
