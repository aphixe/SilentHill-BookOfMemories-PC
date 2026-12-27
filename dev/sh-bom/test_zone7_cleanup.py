"""US 1.01 cleanup cycles, local padlocks, and multiplayer exclusions."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

pack = Path("packs/PCSE00011").resolve()
for version, v in tomllib.loads((pack / "pack.toml").read_text())["versions"].items():
    assert ("sh_door_key" in v["IHOOKS"]) == (version == "1.01")
    assert ("sh_cleanup_begin" in v["HOOKS"]) == (version == "1.01")
    assert v["IHOOKS"].count("branch_if_") == (3 if version == "1.01" else 0)

source = r"""
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
typedef struct { uint32_t r[16]; } Cpu;
#define RD32(p) ((p)==100 ? 45u : 0u)
#include "book_doors.h"
#include "cleanup.h"
int main(int argc, char **argv) {
    Cpu c = {0};
    keyless_init(100);
    int enabled = atoi(argv[1]);
    c.r[4] = 44;
    recomp_ihook_sh_door_key(&c, 0);
    assert(!c.r[0]);
    c.r[4] = 45;
    recomp_ihook_sh_door_key(&c, 0);
    assert(c.r[0] == enabled);
    c.r[0] = 3;
    recomp_ihook_sh_door_key(&c, 0);
    assert(c.r[0] == 3);
    recomp_ihook_sh_door_spend(&c, 4);
    assert(c.r[4] == (enabled ? 0 : 45));
    c.r[14] = 0x8122e161;
    c.r[4] = c.r[12] = c.r[3] = 123;
    for (int pass = 0; pass < 2; pass++) {
        recomp_hook_sh_cleanup_begin(&c);
        for (int repeat = 0; repeat < 2; repeat++) {
            assert(recomp_ihook_branch_if_8139025e_sh_outer(&c) == repeat);
            assert(recomp_ihook_branch_if_81390254_sh_inner(&c) == repeat);
            assert(recomp_ihook_branch_if_8139029a_sh_tail(&c) == repeat);
        }
    }
    c.r[14] = 0;
    assert(!recomp_ihook_branch_if_8139025e_sh_outer(&c));
}
"""
with tempfile.TemporaryDirectory() as folder:
    exe = Path(folder) / "test.exe"
    subprocess.run([os.getenv("CC", "gcc"), "-std=c11", "-I", pack, "-x", "c", "-", "-o", exe],
                   input=source, text=True, check=True)
    exclusions = ("SH_SLOT", "BOM_ROOM", "BOM_PEERS")
    env = {k: v for k, v in os.environ.items() if k not in (*exclusions, "SH_KEYLESS_DOORS")}
    for value, flag in [(None, None), ("0", None), ("1", None), *(("1", f) for f in exclusions)]:
        settings = env.copy()
        if value:
            settings["SH_KEYLESS_DOORS"] = value
        if flag:
            settings[flag] = "1"
        subprocess.run([exe, str(int(value == "1" and not flag))], env=settings, check=True)
print("Cleanup and optional padlock checks passed")
