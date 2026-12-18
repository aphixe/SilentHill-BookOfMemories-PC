"""Setup selection and overlay tests. No game files or firmware required."""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "releases"))
import game_content as content


class ContentTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.base = self.root / "app" / content.TITLE
        self.update = self.root / "patch" / content.TITLE
        self.pack = self.root / "dlc" / content.TITLE / content.ADDON
        self.make_folder(self.base, "gd", "01.00")
        self.make_folder(self.update, "gp", "01.01")
        self.make_folder(self.pack, "ac", "", content.DLC_ID)

    def make_folder(self, folder, kind, version, cid=content.GAME_ID):
        (folder / "sce_sys").mkdir(parents=True, exist_ok=True)
        (folder / "sce_sys/param.sfo").write_bytes(content.packs.SFO.build_sfo({
            "APP_VER": version, "CATEGORY": kind, "TITLE_ID": content.TITLE, "CONTENT_ID": cid,
        }))
        (folder / ("data.dat" if kind == "ac" else "eboot.bin")).touch()

    def test_optional_patch(self):
        self.assertEqual(content.select(self.base.parent), (self.base, None, None, None))
        self.assertEqual(content.select(self.base, self.update.parent), (self.base, self.update, None, None))

    def test_mismatched_update(self):
        for version, cid in [("01.02", content.GAME_ID), ("01.01", "OTHER")]:
            self.make_folder(self.update, "gp", version, cid)
            with self.assertRaisesRegex(ValueError, "v1.01"):
                content.select(self.base, self.update)

    def test_pack_dependencies(self):
        with self.assertRaisesRegex(ValueError, "requires"):
            content.select(self.base, dlc=self.pack)
        with self.assertRaisesRegex(ValueError, "license"):
            content.select(self.base, self.update, self.root)
        with self.assertRaisesRegex(ValueError, "license"):
            content.select(self.base, self.update, self.pack, self.base / "eboot.bin")
        with self.assertRaisesRegex(ValueError, "clear"):
            content.select(self.base, license_file="unused")

    def test_license_location(self):
        file = self.root / "license/addcont" / content.TITLE / content.ADDON / "test.rif"
        file.parent.mkdir(parents=True)
        file.touch()
        with patch.object(content.packs, "licence_content_id", return_value=content.DLC_ID):
            expected = self.base, self.update, self.pack, file
            self.assertEqual(content.select(self.base, self.update, self.root), expected)
            self.assertEqual(content.select(self.base, self.update, self.pack, file), expected)

    def test_patch_overrides_mixed_case(self):
        (self.base / "Data").mkdir()
        (self.base / "Data/language.pod").write_bytes(b"base")
        (self.update / "DATA").mkdir()
        (self.update / "DATA/LANGUAGE.POD").write_bytes(b"patch")
        out = self.root / "out"
        content.packs.layer(str(self.base), str(self.update), str(out))
        self.assertEqual(list(out.rglob("*.pod")), [out / "Data/language.pod"])
        self.assertEqual((out / "Data/language.pod").read_bytes(), b"patch")
        self.assertEqual((self.base / "Data/language.pod").read_bytes(), b"base")


if __name__ == "__main__":
    unittest.main()
