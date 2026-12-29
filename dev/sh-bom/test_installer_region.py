"""Run against a local setup executable. Optional arguments are US backup, installed base and patch."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "decrypt"))
from vitadecrypt.sfo import build_sfo


def check(folder, *expected, status=0):
    p = subprocess.run([sys.argv[1], "--check-compatibility", str(folder)],
                       capture_output=True, text=True, timeout=10)
    assert p.returncode == status, (p.returncode, p.stdout, p.stderr)
    assert str(folder) not in p.stdout
    for token in expected:
        assert token in p.stdout, p.stdout
    print("OK", *expected)


mac = sys.platform == "darwin" and Path(sys.argv[1]).parent.name == "MacOS"

if len(sys.argv) > 2:
    raw, base, patch = sys.argv[2:5]
    check(raw, "US PCSE00011", "Layout unavailable", "selection: unavailable" if mac else "selection: accepted")
    check(base, "base 1.00", "Matches US header", "selection: accepted")
    check(patch, "patch 1.01", "Matches US header", "optional for patch", "selection: unavailable")

with tempfile.TemporaryDirectory() as tmp:
    parent = Path(tmp)
    check(parent, "Missing", status=2)
    root = parent / "ux0/app/PCSB00115"
    meta = root / "sce_sys/param.sfo"
    meta.parent.mkdir(parents=True)
    meta.write_bytes(b"\x00PSF" + b"\xff"*32)
    check(parent, "mismatched EU base", status=2)
    meta.write_bytes(build_sfo(dict(TITLE_ID="PCSB00115", CATEGORY="gd", APP_VER="01.00", CONTENT_ID="EP0101-PCSB00115_00-SILENTHILLBOOKOM")))
    check(root, "EU base game", "missing or incomplete", status=2)
    data = bytearray(4096)
    struct.pack_into("<4s60xQQ", data, 0, b"SCE\0", 160, 224)
    struct.pack_into("<4sH12xH4xI14xHH", data, 160, b"\x7fELF", 257, 40, 0x569308, 32, 2)
    for offset, addr, size, mem, flags in [(224, 0x81000000, 6981500, 6982056, 5),
                                            (256, 0x816a9000, 206948, 12974332, 6)]:
        struct.pack_into("<I4xI4xIII", data, offset, 1, addr, size, mem, flags)
    for name, header, size in [("eboot.bin", data, 3807536), ("language.pod", b"POD5", 1437989),
                               ("common.pod", b"POD5", 4), ("pp2desnd.pod", b"POD5", 4)]:
        with (root/name).open("wb") as f:
            f.write(header)
            f.truncate(size)
    check(parent, "EU PCSB00115", "Matches EU header", "Sound banks de")
    if mac:
        check(root, "Matches EU header", "selection: unavailable")
        # This test exercises the picker. Setup checks the actual SHA before compiling.
        (root/"eboot.bin.elf").write_bytes(b"fixture")
    check(root, "0x569308", "match the reported EU", "selection: accepted")
    ux = parent / "ux0"
    addon = ux / "addcont/PCSB00115/SILENTHILLBOOKD1"
    patch = ux / "patch/PCSB00115"
    for directory in (addon, patch):
        (directory/"sce_sys").mkdir(parents=True)
    addon_meta = addon/"sce_sys/param.sfo"
    addon_meta.write_bytes(build_sfo(dict(TITLE_ID="PCSB00115", CATEGORY="ac", VERSION="01.00",
                                          CONTENT_ID="EP0101-PCSB00115_00-SILENTHILLBOOKD1")))
    (addon/"data.dat").write_bytes(b"fixture")
    patch_meta = patch/"sce_sys/param.sfo"
    patch_meta.write_bytes(meta.read_bytes())
    check(ux, "Mismatched EU update", status=2)
    patch_meta.write_bytes(build_sfo(dict(TITLE_ID="PCSB00115", CATEGORY="gp", APP_VER="01.01",
                                          CONTENT_ID="EP0101-PCSB00115_00-SILENTHILLBOOKOM")))
    check(ux, "requires update", status=2)
    (patch/"eboot.bin").write_bytes(data)
    (patch/"language.pod").write_bytes(b"POD5")
    check(parent, "base 1.00", "patch 1.01", "data.dat present", "selection: unavailable")
    addon_meta.write_bytes(meta.read_bytes())
    check(ux, "mismatched EU Expansion Pack", status=2)
    if mac:
        (root/"eboot.bin.elf").unlink()
    (root/"eboot.bin").write_bytes(b"SCE\0" + bytes(61) + b"\xff"*8)
    check(root, "Layout unavailable", "selection: unavailable")

if len(sys.argv) == 6:
    packages = Path(sys.argv[5])
    check(packages, "Base 1.00 found", "Update 1.01 found", "Expansion Pack 1.00 found",
          "selection: unavailable")
    for part in packages.glob("*/*.pkg"):
        check(part.parent, "found", "missing", "selection: unavailable", status=2)
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        with next(packages.glob("*/*.pkg")).open("rb") as f:
            (folder/"short.pkg").write_bytes(f.read(65536))
        check(folder, "damaged", status=2)
