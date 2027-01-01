"""Exercise the R3 hook with a simulated native candidate list, then check stick rotation."""
from pathlib import Path
import os
import subprocess
import tempfile

camera = Path("runtime/core/book_camera.h").read_text(encoding="utf8")
window = Path("runtime/ui/window.c").read_text(encoding="utf8")
source = r"""
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
typedef struct { uint32_t r[16]; } Cpu;
static struct { uint32_t player; } cheats = {4};
static uint32_t words[1024];
#define G(a) ((unsigned char*)words+(a))
#define RD32(a) words[(a)/4]
static uint32_t game_addr(const char *key) { return !strcmp(key,"lock_lr") ? 123 : 200; }
int sysmem_read_record(uint32_t addr, void *out, uint32_t n) {
    if (addr > sizeof words-n) return 0;
    memcpy(out,G(addr),n);
    return 1;
}
#include "book_lock.h"
static uint64_t timer = 100000;
static uint64_t now_us(void) {return timer;}
static int book_lock;
static uint64_t combat_frame;
static uint64_t display_frames(void) {return 1;}
"""
source += window[window.index("static int orbit_angle;"):window.index("float window_book_fade(")]
source += r"""
enum { SDL_EVENT_KEY_DOWN=1, SDL_EVENT_KEY_UP, SDL_EVENT_MOUSE_BUTTON_DOWN, SDL_EVENT_MOUSE_BUTTON_UP, SDL_EVENT_WINDOW_FOCUS_LOST,
       SDLK_TAB, SDL_BUTTON_MIDDLE, SDL_KMOD_CTRL=1, SDL_KMOD_ALT=2, SDL_KMOD_GUI=4, SDL_KMOD_SHIFT=8 };
typedef struct { int type; struct {int key, repeat, mod;} key; struct {int button;} button; } SDL_Event;
static int cur_mode, kbm_auto, enabled=1, active=1;
static int book_controls(void) {return 1;}
static int display_pstv_active(void) {return 0;}
static int settings_int(const char *key, int fallback) {return enabled;}
static int book_combat_active(void) {return active;}
static void kbm_used(void) {}
"""
source += window[window.index("enum { TARGET_TAB ="):window.index("static int book_shortcut(SDL_Keycode key, int repeat) {")]
source += camera[:camera.index("static int book_locked_enemy")]
source += r"""
static void actor(int index, unsigned ptr, float x, float y, float z, int valid) {
    RD32(64+8*index) = ptr;
    memcpy(G(ptr+0x8c),(float[]){x,y,z},12);
    *G(ptr+200) = valid;
}
int main(void) {
    SDL_Event tab = {.type=SDL_EVENT_KEY_DOWN, .key={SDLK_TAB}};
    SDL_Event mouse = {.type=SDL_EVENT_MOUSE_BUTTON_DOWN, .button={SDL_BUTTON_MIDDLE}};
    active=0;
    assert(!book_target_event(&tab) && !book_target_event(&mouse));
    active=1; enabled=0;
    assert(!book_target_event(&tab) && !book_target_event(&mouse));
    enabled=1;
    for(int mod=1;mod<=8;mod*=2) {
        tab.key.mod=mod;
        assert(!book_target_event(&tab) && !book_lock);
    }
    tab.key.mod=0;
    assert(book_target_event(&tab) && book_lock==1);
    tab.key.repeat=1;
    assert(book_target_event(&tab) && book_lock==1);
    tab.type=SDL_EVENT_KEY_UP;
    assert(book_target_event(&tab) && book_lock==1);
    book_lock=BOOK_LOCKED;
    assert(book_target_event(&mouse) && book_lock==BOOK_LOCKED);
    mouse.type=SDL_EVENT_MOUSE_BUTTON_UP;
    assert(book_target_event(&mouse) && book_lock==BOOK_RELEASE_FOR_NEXT);
    for (int button=TARGET_TAB;button<=TARGET_PAD;button++) {
        book_lock=BOOK_LOCKED;
        book_target_press(button,1);
        timer+=400001;
        book_target_hold();
        book_target_press(button,0);
        assert(!book_lock);
    }
    Cpu c = {0};
    RD32(4) = c.r[5] = 256;
    c.r[1]=64; c.r[4]=16; c.r[13]=32;
    RD32(28)=4;
    actor(0,512,10,0,0,1);
    actor(1,768,1,0,0,0);
    actor(2,1024,3,0,4,1);
    actor(3,1280,0,9,0,1);
    window_book_combat(256,0);
    c.r[0]=512;
    book_lock=1;
    recomp_ihook_sh_nearest(&c,0);
    assert(c.r[0]==512); // unrelated caller
    RD32(44)=123;
    book_lock=0;
    recomp_ihook_sh_nearest(&c,0);
    assert(c.r[0]==512); // ordinary targeting
    book_lock=1;
    recomp_ihook_sh_nearest(&c,0);
    assert(c.r[0]==1024);
    window_book_combat(256,1);
    actor(0,512,2,0,0,1);
    window_book_combat(256,1);
    assert(book_lock==2 && c.r[0]==1024);
    // A closer newcomer waits for a tap. Visit all three before wrapping.
    const unsigned expected[]={512,1280,512,1024};
    for (unsigned i=0;i<4;i++) {
        book_target_press(TARGET_PAD,1);
        book_target_press(TARGET_PAD,0);
        assert(book_lock==BOOK_RELEASE_FOR_NEXT);
        window_book_combat(256,0);
        assert(book_lock==BOOK_NEXT);
        recomp_ihook_sh_nearest(&c,0);
        assert(c.r[0]==expected[i]);
        window_book_combat(256,1);
    }
    *G(512+200)=*G(1280+200)=0;
    book_lock=BOOK_NEXT;
    recomp_ihook_sh_nearest(&c,0);
    assert(c.r[0]==1024);
    window_book_combat(256,1);
    *G(512+200)=1;
    recomp_ihook_sh_nearest(&c,0);
    assert(!book_lock && !c.r[0]); // invalid target can't switch silently
    book_lock=1;
    recomp_ihook_sh_nearest(&c,0);
    assert(c.r[0]==512);
    for(int i=0;i<16;i++) window_book_combat(256,0);
    assert(!book_lock);
    for(int i=-16;i<=16;i++) {
        float a=i*3.141593f/16;
        window_book_set_orbit(a);
        for(int sign=-1;sign<=1;sign+=2) {
            uint8_t s[4]={128+sign*100,128,128,128};
            book_orbit_input(s);
            float x=s[0]-128, y=s[1]-128;
            x=copysignf(fmaxf(0,fabsf(x)-24),x);
            y=copysignf(fmaxf(0,fabsf(y)-24),y);
            assert(fabsf(x-sign*76*cosf(a))<.6f && fabsf(y-sign*76*sinf(a))<.6f);
        }
    }
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "lock.exe"
    subprocess.run([os.getenv("CC", "gcc"), "-std=c11", "-Iruntime/core", "-x", "c", "-", "-o", exe, "-lm"],
                   input=source, text=True, check=True)
    subprocess.run([exe], check=True)
print("R3 selection, release and orbit checks passed")
