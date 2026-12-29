"""Run against a local setup executable. Optional arguments are US backup, installed base and patch."""
import os
from pathlib import Path
import shutil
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
    if mac:
        firmware = parent / "firmware"
        for module in ("os0/us/libgpu_es4.suprx.elf", "os0/us/libgxm_es4.suprx.elf",
                       "vs0/sys/external/libscemp4.suprx.elf"):
            file = firmware / module
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(b"\x7fELF\x01\x01\x01" + bytes(11) + b"\x28\x00" + bytes(32))
        target = parent / "install"
        cmd = [sys.argv[1], "--install", "--target", str(target),
               "--firmware", str(firmware), "--game", str(root)]
        missing = subprocess.run(cmd, capture_output=True, text=True, timeout=10)
        assert missing.returncode == 2 and "Choose your own base game license" in missing.stderr, missing
        assert not target.exists()
        print("OK Mac setup requires an explicit base game license")
        wrong = parent / "wrong.rif"
        wrong_id = b"UP0101-PCSE00011_00-SILENTHILLBOOKOM"
        wrong.write_bytes(bytes(16) + wrong_id.ljust(48, b"\0") + bytes(448))
        mismatch = subprocess.run([*cmd, "--base-license", str(wrong)],
                                  capture_output=True, text=True, timeout=10)
        assert mismatch.returncode == 2 and "does not match the selected game region" in mismatch.stderr, mismatch
        assert not target.exists()
        print("OK Mac setup rejects a license for the wrong region before building")

        license_file = parent / "matching.rif"
        content_id = b"EP0101-PCSB00115_00-SILENTHILLBOOKOM"
        license_file.write_bytes(bytes(16) + content_id.ljust(48, b"\0") + bytes(448))

        home = parent / "home"
        nativ_firmware = home / "Library/Application Support/ProjectNativ/Nativ/library/firmware"
        for version in ("3.65", "3.74"):
            shutil.copytree(firmware, nativ_firmware / version)
        (nativ_firmware / "3.75").mkdir()
        fake_home = {**os.environ, "HOME": str(home)}
        detected_target = parent / "autodetected"
        detected = subprocess.run(
            [sys.argv[1], "--install", "--target", str(detected_target), "--game", str(root),
             "--base-license", str(license_file)],
            env=fake_home, capture_output=True, text=True, timeout=10,
        )
        assert detected.returncode == 1 and f"Using firmware from {nativ_firmware / '3.74'}" in detected.stderr, detected
        assert "Expected PCSB00115 1.00 eboot.bin.elf" in (detected_target / "setup.log").read_text()
        print("OK Mac setup finds the newest compatible firmware in Project Nativ's default library")

        pup = parent / "PSVUPDAT.PUP"
        pup.write_bytes(b"SCEUF" + bytes(27))
        firmware_file = subprocess.run([*cmd, "--base-license", str(license_file), "--firmware", str(pup)],
                                       env=fake_home, capture_output=True, text=True, timeout=10)
        assert firmware_file.returncode == 2 and "Choose an extracted Vita firmware folder" in firmware_file.stderr, firmware_file
        assert not target.exists()
        print("OK Mac setup requires an extracted firmware folder")

        source = parent / "first portable install"
        destination = parent / "second portable install"
        slot = Path("PCSB00115/data0000.bin")
        for install, data in ((source, b"exported save"), (destination, b"old save")):
            file = install / "Saves" / slot
            file.parent.mkdir(parents=True)
            file.write_bytes(data)
        archive = parent / "exported saves.zip"
        subprocess.run([sys.argv[1], "--root", str(source), "--export", str(archive)],
                       check=True, timeout=10)
        subprocess.run([sys.argv[1], "--root", str(destination), "--import", str(archive)],
                       check=True, timeout=10)
        assert (destination / "Saves" / slot).read_bytes() == b"exported save"
        backups = list((destination / "Save Backups").glob("*/PCSB00115/data0000.bin"))
        assert len(backups) == 1 and backups[0].read_bytes() == b"old save"
        subprocess.run([sys.argv[1], "--root", str(source), "--import", str(destination / "Saves")],
                       check=True, timeout=10)
        assert (source / "Saves" / slot).read_bytes() == b"exported save"
        print("OK portable saves transfer by ZIP and folder, with a backup on import")

        linked_game = parent / "linked install/Game"
        (linked_game / "fs/app0").mkdir(parents=True)
        (linked_game / "launch.cfg").write_text("exe=game_host\n")
        (linked_game / "library-linked").touch()
        (linked_game / "fs/app0/game.pod").symlink_to(parent / "missing game.pod")
        broken_link = subprocess.run([sys.argv[1], "--root", str(linked_game.parent), "--play"],
                                     capture_output=True, text=True, timeout=10)
        assert broken_link.returncode == 1 and "Linked game files are missing" in broken_link.stderr, broken_link
        print("OK Mac launcher reports missing library files before launching")

        library = nativ_firmware.parent
        nativ_game = library / "decrypted/PCSB00115"
        shutil.copytree(root, nativ_game / "app0")
        shutil.copyfile(license_file, nativ_game / "license.rif")
        nativ_patch_meta = nativ_game / "patch0/sce_sys/param.sfo"
        nativ_patch_meta.parent.mkdir(parents=True)
        nativ_patch_meta.write_bytes(build_sfo(dict(TITLE_ID="PCSB00115", CATEGORY="gp", APP_VER="01.01")))
        (nativ_game / "patch0/eboot.bin.elf").write_bytes(b"patch fixture")
        nativ_dlc = library / "decrypted/addcont/PCSB00115/SILENTHILLBOOKD1"
        nativ_dlc.mkdir(parents=True)
        (nativ_dlc / "data.dat").write_bytes(bytes(13))
        library_target = parent / "from library"
        library_cmd = [sys.argv[1], "--install", "--target", str(library_target)]
        discovered = subprocess.run(library_cmd, env=fake_home, capture_output=True, text=True, timeout=10)
        assert discovered.returncode == 1 and "PCSB00115 v1.01 with Expansion Pack" in discovered.stderr, discovered
        assert "Expected PCSB00115 1.00 eboot.bin.elf" in (library_target / "setup.log").read_text()
        print("OK Mac setup selects the library base, matching license, patch and Expansion Pack")

        us_base = library / "decrypted/PCSE00011/app0"
        (us_base / "sce_sys").mkdir(parents=True)
        (us_base / "eboot.bin.elf").write_bytes(b"fixture")
        (us_base / "sce_sys/param.sfo").write_bytes(build_sfo(dict(
            TITLE_ID="PCSE00011", CATEGORY="gd", APP_VER="01.00",
            CONTENT_ID="UP0101-PCSE00011_00-SILENTHILLBOOKOM")))
        ambiguous = subprocess.run(library_cmd, env=fake_home, capture_output=True, text=True, timeout=10)
        assert ambiguous.returncode == 2 and "Choose a Project Nativ backup" in ambiguous.stderr, ambiguous
        print("OK Mac setup asks for a selection when both regions are available")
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
