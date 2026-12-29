"""Regression tests for the regional archive selector and the portable app copy."""
import contextlib
import hashlib
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "releases/mac"))
import install


class Setup(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        for region in install.TITLES:
            for version in ("100", "101"):
                with zipfile.ZipFile(self.root / f"Mac-{region}-{version}-private.zip", "w") as z:
                    z.writestr("fs/app0/eboot.bin.elf", region + version)
                    z.writestr("firmware/vita3k/test", "module")
                    z.writestr("windows-reference/game.img", "ignore")
            with zipfile.ZipFile(self.root / f"Mac-{region}-Expansion-101-private.zip", "w") as z:
                z.writestr(f"fs/addcont0/{install.ADDON}/data.dat", "sample")
        def versions(path):
            region = "EU" if "PCSB00115" in path else "US"
            return None, {"1." + v[1:]: {"sha256": hashlib.sha256((region + v).encode()).hexdigest()}
                          for v in ("100", "101")}
        for mock in (patch.object(install.packconf, "read", versions),
                     patch.object(install, "DLC_HASH", hashlib.sha256(b"sample").hexdigest())):
            mock.start()
            self.addCleanup(mock.stop)

    def test_matrix(self):
        for region in install.TITLES:
            for version in ("100", "101"):
                for expansion in (True, False):
                    with self.subTest(region=region, version=version, expansion=expansion):
                        dump = self.root / f"{region}-{version}-{expansion}"
                        if version == "100" and expansion:
                            with self.assertRaises(ValueError):
                                install.prepare(self.root, region, version, expansion, dump)
                            continue
                        with contextlib.redirect_stdout(io.StringIO()):
                            work = install.prepare(self.root, region, version, expansion, dump)
                        self.assertEqual((work / "app0/eboot.bin.elf").read_text(), region + version)
                        self.assertEqual((work / "expansion.dat").exists(), expansion)
                        self.assertTrue((dump / "firmware/vita3k/test").exists())
                        self.assertFalse((dump / "windows-reference").exists())

    def test_wrong_region(self):
        (self.root / "Mac-US-101-private.zip").replace(self.root / "Mac-EU-101-private.zip")
        with self.assertRaisesRegex(ValueError, "Wrong game region"):
            install.prepare(self.root, "EU", "101", False, self.root / "dump")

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
