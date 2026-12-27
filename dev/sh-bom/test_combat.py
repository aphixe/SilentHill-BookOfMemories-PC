"""Run the US 1.01 item and audio checks with local test objects and a mock clock."""
from pathlib import Path
import os
import subprocess
import tempfile
import tomllib

root = Path(__file__).resolve().parents[2]
for title in ("PCSE00011", "PCSB00115"):
    pack = root / "packs" / title / "pack.toml"
    for version, cfg in tomllib.loads(pack.read_text(encoding="utf-8"))["versions"].items():
        selected = (title, version) == ("PCSE00011", "1.01")
        for site in ("0x8113d6c6:guard_sh_item_update", "0x8113d91c:guard_sh_item_update",
                     "0x813c7306:guard_sh_audio_tick", "0x812faa8a:guard_sh_visibility",
                     "0x81092934:guard_sh_weapon_trail"):
            assert (site in cfg["HOOKS"].split()) == selected
        assert ("0x813c7360:skip_null_813c7364" in cfg["IHOOKS"].split()) == selected

source = r"""
#include "rt.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
enum { ITEM = 0x2000, TOP = 0x4000 };
static uint32_t lock, waits, owner;
static uint8_t active;
enum { WORLD = 0x81010000u, CELL = 0x81020000u };
static uint32_t cells, entries, cell, refs, index, nreads;
static uint32_t read_word(uint32_t p) {
    if (p == 0x8232d4f8u) return lock;
    if (p == WORLD + 0x688) return cells;
    if (p == WORLD + 0xe94) return entries;
    if (p >= WORLD + 0x68c && p < WORLD + 0xe8c) return cell;
    if (p == CELL + 0xb84) return refs;
    if (p >= CELL + 0xb88 && p < CELL + 0xd88) { ++nreads; return index; }
    assert(p == ITEM + 0x6a4);
    return owner;
}
static uint8_t read_byte(uint32_t p) {
    assert(p == ITEM + 0x711);
    return active;
}
int guest_mem_ranges(uint32_t *lo, uint32_t *hi, int max) {
    assert(max >= 2);
    lo[0] = 0x81000000u; hi[0] = 0x81100000u;
    lo[1] = ITEM; hi[1] = TOP;
    return 2;
}
static void wait_for_audio(unsigned n) { assert(n == 5000); ++waits; }
#define usleep wait_for_audio
#define RD8 read_byte
#define RD32 read_word
#define WR32(a,b) assert(0)
#include "spatial.h"
static const char *trails;
static const char *test_option(const char *key) {
    assert(!strcmp(key, "SH_NO_WEAPON_TRAILS"));
    return trails;
}
#define getenv test_option
#include "combat.h"
#undef getenv
int main(void) {
    Cpu c = {0};
    assert(recomp_hook_guard_sh_item_update(&c));
    c.r[0] = TOP - 0x710;
    assert(recomp_hook_guard_sh_item_update(&c));
    c.r[0] = ITEM;
    owner = 0xbea7d1c4u;
    assert(!recomp_hook_guard_sh_item_update(&c));
    active = 1;
    assert(recomp_hook_guard_sh_item_update(&c));
    owner = 0;
    assert(!recomp_hook_guard_sh_item_update(&c));
    owner = TOP - 0xe8;
    assert(!recomp_hook_guard_sh_item_update(&c));
    owner += 4;
    assert(recomp_hook_guard_sh_item_update(&c));
    owner = 0x81010000u;
    assert(!recomp_hook_guard_sh_item_update(&c));
    owner++;
    assert(recomp_hook_guard_sh_item_update(&c));
    owner = ITEM + 0x800;
    assert(!recomp_hook_guard_sh_item_update(&c));
    assert(c.r[0] == ITEM && !c.stop);

    lock = 0x2100;
    assert(!recomp_hook_guard_sh_audio_tick(&c) && !waits);
    lock = 0;
    assert(recomp_hook_guard_sh_audio_tick(&c) && waits == 1);
    lock = 0x2100;
    c.r[0] = 0;
    assert(recomp_hook_guard_sh_audio_tick(&c) && waits == 2);
    c.r[0] = ITEM;
    assert(!recomp_hook_guard_sh_audio_tick(&c) && waits == 2);
    assert(c.r[0] == ITEM && !c.stop);
    c.r[0] = 0;
    assert(recomp_hook_guard_sh_visibility(&c));
    c.r[0] = WORLD;
    assert(!recomp_hook_guard_sh_visibility(&c));
    cells = 512; entries = 2000; cell = CELL; refs = 128; index = 1999;
    assert(!recomp_hook_guard_sh_visibility(&c) && nreads == 512 * 128);
    nreads = 0;
    cells = 513;
    assert(recomp_hook_guard_sh_visibility(&c) && !nreads);
    cells = 1;
    entries = 2001;
    assert(recomp_hook_guard_sh_visibility(&c) && !nreads);
    entries = UINT32_MAX;
    assert(recomp_hook_guard_sh_visibility(&c) && !nreads);
    entries = 2000; cell = 0;
    assert(recomp_hook_guard_sh_visibility(&c) && !nreads);
    cell = CELL; refs = 129;
    assert(recomp_hook_guard_sh_visibility(&c) && !nreads);
    refs = 1; index = 2000;
    assert(recomp_hook_guard_sh_visibility(&c) && nreads == 1);
    index = UINT32_MAX;
    assert(recomp_hook_guard_sh_visibility(&c) && nreads == 2);
    index = 0;
    assert(!recomp_hook_guard_sh_visibility(&c) && nreads == 3);
    assert(c.r[0] == WORLD && !c.stop);
    Cpu trail = {{0x2800, 0x3020, 0x1234, 0x5678}};
    Cpu initial = trail;
    const char *normal[] = { NULL, "", "0", "yes", "10" };
    for (int i=0; i<5; ++i) {
        trails = normal[i];
        assert(!recomp_hook_guard_sh_weapon_trail(&trail));
        assert(!memcmp(&initial, &trail, sizeof trail));
    }
    trails = "1";
    assert(recomp_hook_guard_sh_weapon_trail(&trail));
    initial.r[0] = 0;
    assert(!memcmp(&initial, &trail, sizeof trail));
    puts("Item updates, audio retry, visibility and optional trail checks passed");
}
"""

cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / ("combat.exe" if os.name == "nt" else "combat")
    subprocess.run([cc, "-std=c11", "-I", root / "recompiler", "-I", root / "runtime/core",
                    "-I", root / "packs/PCSE00011", "-x", "c", "-", "-o", exe, "-lm"],
                   input=source.encode(), check=True)
    subprocess.run([exe], check=True, timeout=10)
