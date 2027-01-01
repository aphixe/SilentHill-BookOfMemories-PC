"""Run the VR camera hook with a synthetic pose, player and combat target."""
from pathlib import Path
import os, subprocess, tempfile

source = r"""
#include <math.h>
#include <stdint.h>
#include <assert.h>
#include <string.h>
typedef struct { uint32_t r[16]; struct {float f[32];} vfp; } Cpu;
static uint32_t words[4096];
#define G(a) ((unsigned char*)words+(a))
#define RD32(a) words[(a)/4]
static struct { uint32_t player, karma; } cheats = {4,256};
static uint32_t game_addr(const char *name){return 0;}
int window_book_r3_state(void){return 0;}
void window_book_release_target(void){}
int sysmem_read_record(uint32_t a, void *o, uint32_t n){
    if (a > sizeof(words)-n) return 0;
    memcpy(o,G(a),n); return 1;
}
static int third, tracked, samples, shoulder, follow;
static float yaw, pitch, orbit, cutoff, height, theta;
static int settings_int(const char *k,int d){
    if (!strcmp(k,"book_shoulder")) return shoulder;
    if (!strcmp(k,"book_track")) return follow;
    return 1;
}
int book_vr_look(float *p){
    ++samples;
    if (!tracked) return 0;
    memcpy(p,(float[]){.2f,.1f,.4f,.3f,.5f},5*sizeof(float)); return 1;
}
float window_book_distance(void){return 9;}
int window_book_camera(float *x,float *y,float *a,float *b,int *r){
    *x=*y=*a=*b=0; *r=0; return third;
}
void window_book_set_orbit(float v){orbit=v;}
void window_book_combat(uint32_t p,int locked){assert(locked);}
void window_book_target(const float *t,const float *c,float y,float p){yaw=y; pitch=p;}
void window_book_set_fade(float d,float h,float p){cutoff=d; height=h; theta=p;}
#include "book_camera.h"
static Cpu cpu;
enum { VIEW=4096, PLAYER=512, FOE=1024 };
static void tick(float p) {
    memcpy(G(VIEW+0x1c),(float[]){p,.785398f,0},12);
    memcpy(G(VIEW+4),(float[]){-5,12,-5},12);
    recomp_ihook_sh_view(&cpu,0);
}
#define NEAR(a,b) assert(fabsf((a)-(b))<.0001f)
int main(void){
    cpu.r[8]=VIEW; cpu.vfp.f[16]=.033f;
    RD32(4)=RD32(VIEW+0x98c)=PLAYER;
    RD32(PLAYER+272)=FOE; RD32(FOE)=0x81001000;
    memcpy(G(FOE+0x8c),(float[]){3,0,4},12);
    tracked=1; tick(.95f);
    NEAR(yaw,.985398f); NEAR(pitch,.85f); NEAR(height,12.3f);
    third=1; tick(.95f);
    NEAR(yaw,.2f); NEAR(pitch,.2f); NEAR(orbit,atan2f(3,4)-yaw);
    NEAR(theta,pitch); assert(cutoff>7 && cutoff<9);
    float pos[3]; memcpy(pos,G(VIEW+4),12);
    NEAR(pos[0],.4f); NEAR(pos[1],2.9f+9*sinf(.3f));
    assert(!memcmp(pos,G(VIEW+0x94),12));
    for (int i=0;i<60;i++) tick(.95f);
    NEAR(yaw,.2f); assert(!memcmp(pos,G(VIEW+4),12));
    tracked=0; tick(.95f); NEAR(yaw,0); NEAR(pitch,.3f);
    shoulder=tracked=1; tick(.95f); memcpy(pos,G(VIEW+4),12); NEAR(pos[0],1.7f);
    follow=1; for(int i=0;i<60;i++) tick(.95f);
    NEAR(yaw,atan2f(3,4)-asinf(1.3f/5)+.2f);
    int before=samples; tick(.1f); assert(samples==before && !cutoff);
    third=0; tick(.95f); NEAR(pitch,.85f);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    # Supply a test viewer without loading SDL or opening an OpenXR session.
    Path(tmp, "book_vr.h").write_text("int book_vr_look(float *);\n")
    exe = Path(tmp, "camera.exe")
    subprocess.run([os.getenv("CC","gcc"), "-std=c11", "-I"+tmp, "-Iruntime/core",
                    "-x","c","-","-o",exe,"-lm"], input=source, text=True, check=True)
    subprocess.run([exe], check=True)
print("VR pose, follow, orbit, fade, pose loss and scripted camera checks passed")
