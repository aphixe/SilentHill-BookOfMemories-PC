"""Exercise the front cursor with deterministic stick readings and a fake clock."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[2] / 'runtime/ui/window.c').read_text()
helpers = src[src.index('static uint64_t book_pickup_until'):src.index('static int cur_cross')]
press = src[src.index('if (dn && cur_mode == 1 && !cur_down'):src.index('if (!dn) buttons &= ~CROSS')]
start = src.index('int port = cur_mode - 1;', src.index('/* the bumper cursor: either'))
move = src[start:src.index('\n\t\t\t}\n\t\t}',start)]
code = """
#include <assert.h>
#include <stdint.h>
#include <math.h>
#define book_controls() 1
#define touchpad_active() 0
#define settings_float(a,b) (b)
#define settings_int(a,b) (b)
#define REAR_Y0 0
#define REAR_Y1 1087
#define clampi(a,b,c) ((int)fmin(c,fmax(a,b)))
#define SDL_GetGamepadAxis(p,a) axes[a]
#define now_us() clock_us
enum {SDL_GAMEPAD_AXIS_LEFTX,SDL_GAMEPAD_AXIS_LEFTY,SDL_GAMEPAD_AXIS_RIGHTX,SDL_GAMEPAD_AXIS_RIGHTY};
static uint64_t clock_us=100000;
int cur_mode=1,cur_down,cur_cross,cur_trig[2],cur2_on,cursor_lock,cur_used_l,cur_used_r;
int cur_x[2]={960},cur_y[2]={544},cur2_x[2],cur2_y[2];
""" + helpers + """
void cross(int dn) {
""" + press + """
}
void frame(int lx,int ly,int rx,int ry) {
 int axes[]={lx,ly,rx,ry};
 uint64_t t=clock_us;
 clock_us+=10000;
 double dt=.01;
""" + move + """
 assert(!cur2_on);
}
int main(void) {
 cross(1);
 assert(cur_down);
 for(int i=0;i<5;i++) frame(0,-32767,0,0);
 for(int i=0;i<600;i++) frame(0,-7000,0,-5100);
 assert(cur_x[0]==960 && cur_y[0]==544);
 frame(32767,0,0,-5100);
 assert(cur_x[0]==975 && cur_y[0]==544);
 frame(0,0,0,-32767);
 assert(cur_down && cur_y[0]==529);
 cross(0);
 assert(!cur_down);
 cross(1);
 frame(0,0,0,-32767);
 assert(cur_y[0]==529);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'cursor'
    subprocess.run(['cc','-x','c','-','-lm','-o',exe], input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print('Cursor pickup and drag passed')
