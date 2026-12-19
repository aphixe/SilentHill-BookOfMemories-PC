"""Headless checks for the Zone Select hook. Run from the repository root."""
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib

pack = Path("packs/PCSE00011")
versions = tomllib.loads((pack / "pack.toml").read_text())["versions"]
for version, addr in (("1.00", "8115797c"), ("1.01", "8116bd8c")):
    sites = [s for s in versions[version]["IHOOKS"].split() if s.endswith(":sh_zones")]
    assert sites == [f"0x{addr}:sh_zones"]

text = (pack / "hooks.c").read_text()
start = text.index("void recomp_ihook_sh_zones(")
source = """
#include <stdint.h>
#include <assert.h>
#include <string.h>
#include <stdlib.h>
typedef struct { uint32_t r[16]; } Cpu;
""" + text[start:text.index("\n}", start)+2] + """
int main(int argc, char **argv) {
    unsigned cases[] = {0, 6, 98, 99, 100, UINT32_MAX};
    for (int i = 0; i < 6; ++i) {
        Cpu c = {{0}};
        c.r[5] = cases[i];
        Cpu expected = c;
        recomp_ihook_sh_zones(&c, 4);
        assert(!memcmp(&c, &expected, sizeof c));
        if (argc == 2 && cases[i] < 99) expected.r[5] = 99;
        recomp_ihook_sh_zones(&c, 5);
        assert(!memcmp(&c, &expected, sizeof c));
    }
}
"""
cc = os.getenv("CC", "toolchain/llvm-mingw/bin/clang.exe" if os.name == "nt" else "cc")
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "zones.exe"
    subprocess.run([cc, "-x", "c", "-", "-o", exe], input=source.encode(), check=True)
    for opt in (None, "0", "1", "10"):
        env = os.environ.copy()
        env.pop("SH_UNLOCK_ZONES", None)
        if opt is not None:
            env["SH_UNLOCK_ZONES"] = opt
        subprocess.run([exe, "enabled"] if opt == "1" else [exe], env=env, check=True)
print("Zone Select checks passed")
