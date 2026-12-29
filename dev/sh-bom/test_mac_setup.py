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


class Setup(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.firmware = self.root / "firmware"
        for rel in install.FIRMWARE:
            file = self.firmware / rel
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_bytes(b"module")
        self.dlc = self.root / "dlc"
        self.dlc.mkdir()
        (self.dlc / "data.dat").write_bytes(b"sample-data12")
        for title in install.TITLES:
            for version in ("100", "101"):
                folder = self.root / title / version
                folder.mkdir(parents=True)
                (folder / "eboot.bin.elf").write_bytes((title + version).encode())
                (folder / ("test.pod" if version == "100" else "TEST.POD")).write_text(version)
            modules = self.root / title / "100/sce_module"
            modules.mkdir()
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
                                self.dlc if expansion else None, dump)
                        if version == "100" and expansion:
                            with self.assertRaises(ValueError):
                                install.prepare(*args)
                            continue
                        with contextlib.redirect_stdout(io.StringIO()):
                            work = install.prepare(*args)
                        self.assertEqual((work / "app0/test.pod").read_text(), version)
                        self.assertEqual((base / "test.pod").read_text(), "100")
                        self.assertEqual((work / "expansion.dat").exists(), expansion)
                        self.assertTrue((dump / "firmware/vita3k" / install.FIRMWARE[0]).exists())

    def test_wrong_region(self):
        with self.assertRaisesRegex(ValueError, "PCSE00011 1.01"):
            install.prepare(self.firmware, "PCSE00011", self.root/"PCSE00011/100",
                            self.root/"PCSB00115/101", None, self.root/"dump")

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
