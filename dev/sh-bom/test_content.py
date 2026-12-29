"""Setup selection and overlay tests. No game files or firmware required."""
from pathlib import Path
import struct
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

    def test_european_content(self):
        base = self.root / "app" / content.EU
        update = self.root / "patch" / content.EU
        addon = self.root / "addcont" / content.EU / content.ADDON
        for folder, category, version, cid in [
            (base, "gd", "01.00", content.EU_GAME_ID),
            (update, "gp", "01.01", content.EU_GAME_ID),
            (addon, "ac", "", content.EU_DLC_ID),
        ]:
            (folder / "sce_sys").mkdir(parents=True)
            (folder / "sce_sys/param.sfo").write_bytes(content.packs.SFO.build_sfo({
                "APP_VER": version, "CATEGORY": category, "TITLE_ID": content.EU, "CONTENT_ID": cid,
            }))
            (folder / ("data.dat" if category == "ac" else "eboot.bin")).touch()
        self.assertEqual(content.select(base, update), (base, update, None, None))
        for args in [(base, self.update), (self.base, update), (base, None, addon),
                     (base, update, self.pack), (self.base, self.update, addon), (base, update, addon)]:
            with self.assertRaises(ValueError):
                content.select(*args)
        data = b"test contents"
        (addon / "data.dat").write_bytes(data)
        with patch.object(content, "DLC_HASH", content.sha256(data).hexdigest()):
            self.assertEqual(content.select(base, update, addon), (base, update, addon, None))
            content.prepare_dlc(addon, None, self.root / "marker")
            self.assertEqual((self.root / "marker").read_bytes(), data)
        lic = self.root / "license/app" / content.EU / "test.rif"
        lic.parent.mkdir(parents=True)
        lic.touch()
        with patch.object(content.packs, "licence_content_id", return_value=content.EU_GAME_ID):
            self.assertEqual(content.eu_base_license(base), lic)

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



class TextTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.fs = Path(tmp.name)
        self.app = self.fs / "app0"
        self.app.mkdir()

    @staticmethod
    def archive(table, codes, stride):
        data, directory, names = bytearray(384), bytearray(), bytearray()
        data[:4] = b"POD5"
        for code in codes:
            entry = struct.pack("<III", len(names), len(code), len(data))
            directory.extend(entry.ljust(stride, b"\0"))
            names.extend(f"world\\{code}\\{table}\0".encode())
            data.extend(code.encode())
        struct.pack_into("<I", data, 88, len(codes))
        struct.pack_into("<III", data, 264, len(data), 0, len(names))
        return bytes(data + directory + names)

    def test_both_us_tables(self):
        for table in ("global.txt", "global1.txt"):
            with self.subTest(table=table):
                original = self.archive(table, ["de", "en", "it", "ja"], 28)
                path = self.app / "LANGUAGE.POD"
                path.write_bytes(original)
                content.prepare_text(self.app, self.fs)
                self.assertEqual(original, path.read_bytes())
                index, = struct.unpack_from("<I", original, 264)
                for code in ("de", "it", "ja"):
                    alt = (self.fs / f"language_{code}.pod").read_bytes()
                    size, start = struct.unpack_from("<II", alt, index + 28 + 4)
                    self.assertEqual(alt[start:start + size], code.encode())
                    self.assertEqual(original[:index + 32], alt[:index + 32])
                    self.assertEqual(original[index + 56:], alt[index + 56:])

    def test_base_duplicate_preserves_source(self):
        original = self.archive("global.txt", ["en"], 32)
        backup = self.fs / "backup.pod"
        backup.write_bytes(original)
        level = self.app / "PP2GENERAL.POD"
        for link in (level.hardlink_to, level.symlink_to):
            with self.subTest(link=link.__name__):
                link(backup)
                content._remove_duplicate_english(self.app, b"en")
                self.assertFalse(level.is_symlink())
                self.assertEqual(backup.read_bytes(), original)
                self.assertEqual(level.read_bytes(), original.replace(b"\\en\\", b"\\ex\\"))
                level.unlink()

    def test_base_texture_staging_keeps_language_fix(self):
        import textures
        app = self.fs / "Game/fs/app0"
        menu = app / "flash/Psp2/mainMenu.swf"
        menu.parent.mkdir(parents=True)
        menu.write_bytes(b"menu")
        original = self.archive("global.txt", ["en"], 32)
        level = app / "pp2general.pod"
        level.write_bytes(original)
        content._remove_duplicate_english(app, b"en")
        prepared = level.read_bytes()
        self.assertNotEqual(prepared, original)
        with patch.object(textures, "US_BASE_MENU", textures.digest(menu)):
            sources = textures.stock_sources(self.fs, self.fs)
        self.assertEqual(sources["app0/pp2general.pod"].read_bytes(), original)
        self.assertEqual(level.read_bytes(), prepared)

    def test_mismatched_text(self):
        path = self.app / "pp2general.pod"
        original = self.archive("global.txt", ["en"], 32)
        path.write_bytes(original)
        with self.assertRaises(ValueError):
            content._remove_duplicate_english(self.app, b"xx")
        self.assertEqual(path.read_bytes(), original)

    def test_bad_directory(self):
        (self.app / "language.pod").write_bytes(b"POD5")
        with self.assertRaises(ValueError):
            content.prepare_text(self.app, self.fs)


if __name__ == "__main__":
    unittest.main()
