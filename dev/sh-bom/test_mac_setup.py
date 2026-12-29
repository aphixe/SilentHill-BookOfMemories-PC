"""Regression tests for the regional folder selector and the portable app copy."""
import contextlib
import hashlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "releases/mac"))
import install

ARM_ELF_HEADER = b"\x7fELF\x01\x01\x01" + bytes(11) + b"\x28\x00" + bytes(32)


class Setup(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.firmware = self.root / "firmware"
        for rel in install.FIRMWARE:
            file = self.firmware / rel
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(ARM_ELF_HEADER)
        self.dlc = self.root / "dlc"
        self.dlc.mkdir()
        (self.dlc / "data.dat").write_bytes(b"sample-data12")
        self.licenses = {}
        for title in install.TITLES:
            for version in ("100", "101"):
                folder = self.root / title / version
                folder.mkdir(parents=True)
                (folder / "eboot.bin.elf").write_bytes((title + version).encode())
                (folder / ("test.pod" if version == "100" else "TEST.POD")).write_text(version)
            modules = self.root / title / "100/sce_module"
            modules.mkdir()
            license_file = self.root / title / "100/base.rif"
            content_id = install.BASE_CONTENT_IDS[title]
            license_file.write_bytes(bytes(16) + content_id.ljust(48, b"\0") + bytes(448))
            self.licenses[title] = license_file
            for lib in ("libc", "libfios2", "libult"):
                (modules / (lib + ".suprx.elf")).write_bytes(b"module")
        def versions(path):
            title = Path(path).parent.name
            return None, {"1." + v[1:]: {"sha256": hashlib.sha256((title + v).encode()).hexdigest()}
                          for v in ("100", "101")}
        for mock in (patch.object(install.packconf, "read", versions),
                     patch.object(install, "DLC_HASH", hashlib.sha256(b"sample-data12").hexdigest())):
            mock.start()
            self.addCleanup(mock.stop)

    def test_matrix(self):
        for title in install.TITLES:
            base = self.root / title / "100"
            update = self.root / title / "101"
            for version in ("100", "101"):
                for expansion in (True, False):
                    with self.subTest(title=title, version=version, expansion=expansion):
                        dump = self.root / f"{title}-{version}-{expansion}"
                        args = (self.firmware, title, base, update if version == "101" else None,
                                self.dlc if expansion else None, dump, self.licenses[title])
                        if version == "100" and expansion:
                            with self.assertRaises(ValueError):
                                install.prepare(*args)
                            continue
                        with contextlib.redirect_stdout(io.StringIO()):
                            work = install.prepare(*args)
                        self.assertEqual((work / "app0/test.pod").read_text(), version)
                        self.assertEqual((base / "test.pod").read_text(), "100")
                        self.assertTrue(self.licenses[title].is_file())
                        self.assertFalse((work / "app0/base.rif").exists())
                        self.assertEqual((work / "expansion.dat").exists(), expansion)
                        self.assertTrue((dump / "firmware/vita3k" / install.FIRMWARE[0]).exists())

    def test_wrong_region(self):
        with self.assertRaisesRegex(ValueError, "PCSE00011 1.01"):
            install.prepare(self.firmware, "PCSE00011", self.root/"PCSE00011/100",
                            self.root/"PCSB00115/101", None, self.root/"dump", self.licenses["PCSE00011"])

    def test_linked_storage_uses_source_files_and_layers_the_patch(self):
        title = "PCSE00011"
        base = self.root / title / "100"
        update = self.root / title / "101"
        stage = self.root / "stage"
        work = install.prepare(self.firmware, title, base, update, self.dlc,
                               stage / "dump", self.licenses[title], linked=True)
        self.assertEqual((work / "app0/test.pod").readlink(), (update / "TEST.POD").resolve())
        self.assertEqual((work / "expansion.dat").readlink(), (self.dlc / "data.dat").resolve())
        self.assertEqual((base / "test.pod").read_text(), "100")
        self.assertFalse((work / "app0/eboot.bin.elf").is_symlink())
        self.assertFalse((work / "app0/base.rif").exists())

        target = self.root / "linked game"
        app = target / "Book of Memories.app"
        app.mkdir(parents=True)
        fs_dir = stage / "Game/fs"
        fs_dir.mkdir(parents=True)
        (work / "app0").rename(fs_dir / "app0")
        (stage / "Saves").mkdir()
        for name in ("LICENSE", "THIRD_PARTY.md"):
            (stage / name).touch()
        install.publish(stage, target, app, "test", linked=True)
        self.assertEqual((target / "Game/fs/app0/test.pod").readlink(), (update / "TEST.POD").resolve())
        self.assertTrue((target / "Game/library-linked").is_file())
        self.assertEqual((update / "TEST.POD").read_text(), "101")

    def test_firmware_elf_staged_under_expected_name(self):
        rel = install.FIRMWARE[0]
        module = self.firmware / rel
        original = module.rename(module.with_suffix(""))
        title = "PCSE00011"
        dump = self.root / "dump"
        install.prepare(self.firmware, title, self.root / title / "100",
                        None, None, dump, self.licenses[title])
        self.assertEqual((dump / "firmware/vita3k" / rel).read_bytes(), ARM_ELF_HEADER)
        self.assertEqual(original.read_bytes(), ARM_ELF_HEADER)
        self.assertFalse(module.exists())

    def test_non_elf_firmware_rejected_before_staging(self):
        module = self.firmware / install.FIRMWARE[0]
        module.write_bytes(b"SCE\0" + bytes(60))
        title = "PCSE00011"
        dump = self.root / "dump"
        with self.assertRaisesRegex(ValueError, "Firmware folder needs.*32-bit ARM ELF"):
            install.prepare(self.firmware, title, self.root / title / "100",
                            None, None, dump, self.licenses[title])
        self.assertFalse(dump.exists())

    def test_license_required_before_staging(self):
        title = "PCSE00011"
        invalid = self.root / "invalid.rif"
        invalid.write_bytes(b"invalid")
        dump = self.root / "dump"
        for license_file, message in (
            (None, "Choose your own base game license"),
            (self.root / "missing.rif", "Choose your own base game license"),
            (invalid, "Choose a Vita base game license"),
            (self.licenses["PCSB00115"], "does not match"),
        ):
            with self.subTest(license_file=license_file):
                with self.assertRaisesRegex(ValueError, message):
                    install.prepare(self.firmware, title, self.root / title / "100",
                                    None, None, dump, license_file)
                self.assertFalse(dump.exists())

    def test_reinstall(self):
        target = self.root / "Portable game"
        app = target / "Book of Memories.app"
        app.mkdir(parents=True)
        for n in range(2):
            stage = self.root / str(n)
            (stage / "Game/fs/app0").mkdir(parents=True)
            (stage / "Saves").mkdir()
            for file in ("LICENSE", "THIRD_PARTY.md", "Game/launch.cfg", "Game/fs/app0/eboot.bin.elf"):
                (stage / file).write_text("same")
            install.publish(stage, target, app, "test")
            if n == 0:
                for name in ("Saves/slot", "Game/settings.ini", "Game/display.cfg", "Textures/enabled"):
                    (target / name).write_text("preserve")
        for name in ("Saves/slot", "Game/settings.ini", "Game/display.cfg", "Textures/enabled"):
            self.assertEqual((target / name).read_text(), "preserve")


if __name__ == "__main__":
    unittest.main()
