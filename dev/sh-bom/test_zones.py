"""Headless checks for the Zone Select hook. Run from the repository root."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

pack = Path("packs/PCSE00011")
for title, base in (("PCSE00011", 0x8115797C), ("PCSB00115", 0x81157B68)):
    versions = tomllib.loads((pack.parent / title / "pack.toml").read_text())["versions"]
    for version, addr in (("1.00", base), ("1.01", 0x8116BD8C)):
        sites = [s for s in versions[version]["IHOOKS"].split() if s.endswith(":sh_zones")]
        assert sites == [f"0x{addr:x}:sh_zones", f"0x{addr+0x44:x}:sh_zones"]

text = (pack / "hooks.c").read_text()
start = text.index("void recomp_ihook_sh_zones(")
hook = text[start:text.index("\n}", start)+2]
assert hook in (pack.parent / "PCSB00115/hooks.c").read_text()
source = """
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
typedef struct { uint32_t r[16]; } Cpu;
""" + hook + """
int main(int argc, char **argv) {
    int zone = atoi(argv[1]);
    unsigned cases[] = {0, 6, 98, 99, 100, UINT32_MAX};
    for (int i = 0; i < 6; ++i) {
        Cpu c = {{0}};
        c.r[4] = c.r[6] = 6;
        c.r[5] = cases[i];
        Cpu expected = c;
        recomp_ihook_sh_zones(&c, 4);
        if (zone) expected.r[4] = zone - 1;
        assert(!memcmp(&c, &expected, sizeof c));
        if ((zone || argc == 3) && cases[i] < 99) expected.r[5] = 99;
        recomp_ihook_sh_zones(&c, 5);
        assert(!memcmp(&c, &expected, sizeof c));
    }
}
"""
cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "zones.exe"
    subprocess.run([cc, "-x", "c", "-", "-o", exe], input=source.encode(), check=True)
    clean = {k: v for k, v in os.environ.items() if k not in ("SH_UNLOCK_ZONES", "SH_TELEPORT_ZONE", "SH_SLOT")}
    for opt in ("0", "1", "10"):
        subprocess.run([exe, "0"] + (["enabled"] if opt == "1" else []),
                       env=dict(clean, SH_UNLOCK_ZONES=opt), check=True)
    for dest in ("", "0", "-1", "1", "17", "100", "101", "2x", "99999999999999"):
        for seat in (None, "0", "1", "2", "3", "invalid"):
            env = dict(clean, SH_TELEPORT_ZONE=dest)
            if seat is not None:
                env["SH_SLOT"] = seat
            expected = dest if dest in ("1", "17", "100") and seat in (None, "0") else "0"
            subprocess.run([exe, expected], env=env, check=True)
print("Zone Select checks passed")
