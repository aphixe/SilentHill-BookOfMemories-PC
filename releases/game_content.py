"""Validate the player's US or European backups and import them into setup's private build folder."""
import argparse
from hashlib import sha256
from pathlib import Path
import shutil
import struct
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "pipeline"))
import vitarecomp as vr
import packs
from vitadecrypt.game import convert_game

TITLE = "PCSE00011"
EU = "PCSB00115"
EU_GAME_ID = "EP0101-PCSB00115_00-SILENTHILLBOOKOM"
GAME_ID = "UP0101-PCSE00011_00-SILENTHILLBOOKOM"
ADDON = "SILENTHILLBOOKD1"
DLC_ID = "UP0101-PCSE00011_00-" + ADDON
EU_DLC_ID = "EP0101-PCSB00115_00-" + ADDON
DLC_HASH = "06a0d3a765df8dbd2106d709cfe9e19a01cd318b02fd5235c43d19da0c36b582"


def _remove_duplicate_english(app, english):
    """US 1.00 level archives can shadow the selected language.pod entry."""
    key = b"world\\en\\global.txt\0"
    for path in app.iterdir():
        if not path.name.lower().startswith("pp2") or path.suffix.lower() != ".pod":
            continue
        with path.open("rb") as f:
            header = f.read(276)
            if len(header) < 276 or header[:4] != b"POD5":
                continue
            count, = struct.unpack_from("<I", header, 88)
            index, _, size = struct.unpack_from("<III", header, 264)
            names = index + 32 * count
            if names + size > path.stat().st_size:
                continue
            f.seek(names)
            offset = f.read(size).find(key)
            if offset < 0:
                continue
            f.seek(index)
            for name, length, start, *_ in struct.iter_unpack("<8I", f.read(32 * count)):
                if name == offset:
                    f.seek(start)
                    if length != len(english) or f.read(length) != english:
                        raise ValueError(f"Unexpected English text in {path.name}")
                    break
            else:
                continue
        # Rename only the duplicate directory entry in the installed copy.
        # Replace the file so a hard-linked source always stays untouched.
        tmp = path.with_suffix(".pod.tmp")
        with path.open("rb") as src, tmp.open("xb") as out:
            shutil.copyfileobj(src, out)
            out.seek(names + offset + len(b"world\\"))
            out.write(b"ex")
        tmp.replace(path)


def prepare_text(app, fs):
    """Point US fallback text at a translation from the same local archive."""
    path = next((p for p in app.iterdir() if p.name.lower() == "language.pod"), None)
    if not path:
        raise ValueError("Missing language.pod in the game backup")
    data = path.read_bytes()
    if len(data) < 276 or data[:4] != b"POD5":
        raise ValueError("Expected a POD5 language.pod")
    count, = struct.unpack_from("<I", data, 88)
    index, _, names_size = struct.unpack_from("<III", data, 264)
    names = index + 28 * count
    if index < 276 or names + names_size != len(data):
        raise ValueError("Unexpected language.pod directory")
    entries = {}
    for pos in range(index, names, 28):
        name, size, start = struct.unpack_from("<III", data, pos)
        if name >= names_size or start + size > index:
            raise ValueError("Invalid language.pod entry")
        key = data[names + name:data.index(b"\0", names + name)].decode("ascii")
        entries[key] = pos
    table = "global1.txt" if "world\\en\\global1.txt" in entries else "global.txt"
    def entry(code):
        key = f"world\\{code}\\{table}"
        if key not in entries:
            raise ValueError(f"Missing {key} in language.pod")
        return entries[key]

    target = entry("en")
    fs.mkdir(parents=True, exist_ok=True)
    for code in ("de", "it", "ja"):
        source = entry(code)
        localized = bytearray(data)
        localized[target + 4:target + 28] = data[source + 4:source + 28]
        (fs / f"language_{code}.pod").write_bytes(localized)
    if table == "global.txt":
        size, start = struct.unpack_from("<II", data, target + 4)
        _remove_duplicate_english(app, data[start:start + size])


def find_copy(folder, kind, region=TITLE):
    root = Path(folder).resolve()
    if kind == "addon":
        paths = [root, root / ADDON, root / region / ADDON]
        paths += [root / sub / region / ADDON for sub in ("dlc", "addcont", "ux0/addcont")]
        label = "Expansion Pack (SILENTHILLBOOKD1)"
    else:
        paths = [root, root / region]
        if kind == "game":
            paths.append(root / EU)
        label = "US or European base game v1.00" if kind == "game" else "matching update v1.01"
    for path in paths:
        info = packs.folder_identity(str(path))
        if not info:
            continue
        category, title, version, _, content = info
        if kind == category == "game" and title == EU and version == "1.00" and content == EU_GAME_ID and (path / "eboot.bin").is_file():
            return path
        if category != kind or title != region:
            continue
        if kind == "addon":
            if content == (EU_DLC_ID if region == EU else DLC_ID) and (path / "data.dat").is_file():
                return path
        elif (version == ("1.00" if kind == "game" else "1.01") and content == (EU_GAME_ID if region == EU else GAME_ID)
              and (path / "eboot.bin").is_file()):
            return path
    raise ValueError(f"Choose the {label} folder, including sce_sys/param.sfo.")


def dlc_license(folder, explicit=None, region=TITLE):
    if explicit:
        choices = [Path(explicit)]
    else:
        choices = [folder / "sce_sys/package/work.bin"]
        choices.extend(folder.glob("*.rif"))
        # The add-on and license trees can be siblings in a Vita backup.
        if folder.parent.name == region and folder.parent.parent.name.lower() in ("dlc", "addcont"):
            backup = folder.parents[2]
            for sub in ("license/addcont", "nodrm/addcont", "nonpdrm/license/addcont"):
                choices.extend((backup / sub / region / ADDON).glob("*.rif"))
    for file in choices:
        if file.is_file() and packs.licence_content_id(str(file)) == (EU_DLC_ID if region == EU else DLC_ID):
            return file.resolve()
    raise ValueError("Select your matching Expansion Pack license (.rif or work.bin).")


def select(game, patch=None, dlc=None, license_file=None):
    if dlc and not patch:
        raise ValueError("The Expansion Pack requires the matching v1.01 update. Select the patch or clear DLC.")
    if license_file and not dlc:
        raise ValueError("Select the Expansion Pack folder or clear the DLC license.")
    base = find_copy(game, "game")
    region = packs.folder_identity(str(base))[1]
    update = find_copy(patch, "update", region) if patch else None
    addon = find_copy(dlc, "addon", region) if dlc else None
    license_path = None
    if addon and (license_file or region != EU or not verified_dlc(addon / "data.dat")):
        license_path = dlc_license(addon, license_file, region)
    return base, update, addon, license_path


def verified_dlc(path):
    return path.stat().st_size == 13 and sha256(path.read_bytes()).hexdigest() == DLC_HASH


def prepare_dlc(folder, license_file, destination):
    eu = packs.folder_identity(str(folder))[1] == EU
    if eu and verified_dlc(folder / "data.dat"):
        shutil.copyfile(folder / "data.dat", destination)
        return
    # Only the player's verified data file belongs in the portable mount.
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        info = convert_game(str(folder), tmp, license_path=str(license_file))
        data = (Path(tmp) / "data.dat").read_bytes()
        if info.content_id != (EU_DLC_ID if eu else DLC_ID) or sha256(data).hexdigest() != DLC_HASH:
            raise ValueError("Expansion Pack data did not match this release. Check your backup.")
        destination.write_bytes(data)


def eu_base_license(base, explicit=None):
    if explicit:
        candidates = [Path(explicit)]
    else:
        candidates = [base / "sce_sys/package/work.bin"]
        if base.name.lower() == "app0":
            candidates.append(base.parent / "license.rif")
        if base.parent.name.lower() == "app":
            candidates.extend((base.parents[1] / "license/app" / EU).glob("*.rif"))
    for path in candidates:
        if path.is_file() and packs.licence_content_id(str(path)) == EU_GAME_ID:
            return path
    if explicit:
        raise ValueError("Choose a matching PCSB00115 base game license.")


def install(game, patch=None, dlc=None, license_file=None, base_license=None):
    base, update, addon, license_path = select(game, patch, dlc, license_file)
    title = packs.folder_identity(str(base))[1]
    if base_license and title != EU:
        raise ValueError("The base license field is for PCSB00115.")
    eu_license = eu_base_license(base, base_license) if title == EU else None
    work = Path(vr.DUMP) / "decrypted" / title
    if work.resolve().is_relative_to(base) or base.is_relative_to(work.resolve()):
        raise ValueError("Select an installation folder separate from the source game.")
    work.mkdir(parents=True, exist_ok=True)
    marker = work / "expansion.dat"
    marker.unlink(missing_ok=True)
    if addon:
        prepare_dlc(addon, license_path, marker)
    versions = vr.packconf.read(str(ROOT / "packs" / title / "pack.toml"))[1]
    for folder, mount, version in [(base, "app0", "1.00"), (update, "patch0", "1.01")]:
        if not folder:
            # A retry can reuse setup's temporary library after a failed build.
            vr.rmtree(str(work / mount))
            continue
        if title == EU and (folder / "eboot.bin.elf").is_file():
            # Existing Project Nativ app0. Work on a private copy for packaging.
            if vr.sha256(str(folder / "eboot.bin.elf")) != versions[version]["sha256"]:
                raise ValueError("Unexpected European executable. Choose PCSB00115 v1.00.")
            vr.rmtree(str(work / mount))
            shutil.copytree(folder, work / mount)
        else:
            args = vr.SELF + ["add", str(folder), "--no-build"]
            if eu_license:
                args += ["--license", str(eu_license)]
            vr.run(args)
        if vr.sha256(str(work / mount / "eboot.bin.elf")) != versions[version]["sha256"]:
            raise ValueError(f"Unexpected executable for {title} v{version}. Check your backup.")
    vr.run(vr.SELF + ["import", title])
    expected = "1.01" if update else "1.00"
    if (work / "version").read_text().strip() != expected:
        raise ValueError(f"Import did not select the requested game version {expected}.")
    print(f"Selected {title} v{expected}, Expansion Pack {'enabled' if addon else 'off'}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game")
    parser.add_argument("--base-license")
    parser.add_argument("--patch")
    parser.add_argument("--dlc")
    parser.add_argument("--dlc-license", dest="license_file")
    args = parser.parse_args()
    try:
        install(**vars(args))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
