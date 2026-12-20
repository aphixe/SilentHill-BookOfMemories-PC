"""Validate independent player cheats and save-sensitive inventory updates."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

hooks = Path("runtime/core/hooks.c").read_text(encoding="utf8")
lookup = hooks[hooks.index("uint32_t game_addr("):hooks.index("/* shared by every")]
source = r"""
#include <stdint.h>
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define RECOMP_GAME_ADDRS CONFIG
LOOKUP
static unsigned char data[256*1024];
/* Project static globals into a disjoint address range for the fixture. */
static unsigned char *ptr(uint32_t a) {
    if (a >= 0x81000000u) a = 0x30000 + (a & 0xffff);
    assert(a <= sizeof data - 4);
    return data+a;
}
static uint32_t RD32(uint32_t a) { uint32_t x; memcpy(&x,ptr(a),4); return x; }
static void WR32(uint32_t a,uint32_t x) { memcpy(ptr(a),&x,4); }
static uint8_t RD8(uint32_t a) { return *ptr(a); }
static void WR8(uint32_t a,uint8_t x) { *ptr(a)=x; }
#include "book_shop.h"
int main(void) {
    shop_init();
    uint32_t p=0x1000, slot=game_addr("local_player"), list=0x20000;
    uint32_t wallet=p+game_addr("wallet"), bag=p+game_addr("backpack");
    uint32_t reg=game_addr("artifacts"), attacks=game_addr("power_attacks");
    assert(slot && reg && attacks && bag>p && wallet+16==p+game_addr("attributes"));
    WR32(slot,p); WR32(wallet,100); WR32(bag,2); WR32(bag+4,2);
    WR32(bag+8,1); WR32(bag+12,123);
    WR32(reg+12,3); WR32(reg+16,list);
    WR32(list+12,4); WR32(list+24+4,1);
    shop_poll(slot);
    assert(RD32(wallet)==100 && RD32(bag)==2);
    WR32(p+game_addr("attributes")+24,8);
    shop_poll(slot);
    int grant=shop_cheats.instant;
    assert(RD32(wallet)==(shop_cheats.money?999999:100));
    assert(RD32(bag)==(grant?5:2) && RD32(bag+4)==RD32(bag));
    assert(RD32(bag+8)==1 && RD32(bag+12)==123);
    assert(RD32(list+12)==4 && RD32(list+48+12)==grant);
    assert(RD32(list+24+12)==(grant && shop_cheats.expansion));
    for (int i=0;i<7;i++) assert(RD8(attacks+i)==grant);
    assert(!RD8(attacks+7));
    WR32(list+12,0); WR32(wallet,50);
    shop_poll(slot);
    assert(!RD32(list+12) && RD32(wallet)==(shop_cheats.money?999999:50));
}
""".replace("LOOKUP", lookup)
cc = os.getenv("CC", "cc")
keys = ("SH_UNLIMITED_MONEY", "SH_INSTANT_REWARDS", "SH_REWARD_EXPANSION")
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder)/"shop.exe"
    for title in ("PCSE00011", "PCSB00115"):
        pack = tomllib.loads(Path("packs", title, "pack.toml").read_text(encoding="utf8"))
        for version, config in pack["versions"].items():
            code = source.replace("CONFIG", '"' + config["GAME_ADDRS"] + '"')
            subprocess.run([cc, "-Iruntime/core", "-x", "c", "-", "-o", exe],
                           input=code.encode(), check=True)
            for mask in range(8):
                flags = {key: str((mask >> i) & 1) for i, key in enumerate(keys)}
                subprocess.run([exe], env={**os.environ, **flags}, check=True)
            print(title, version, "passed 8 player inventory checks")