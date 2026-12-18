"""Validate the player's US backups and import them into setup's private build folder."""
import argparse
from hashlib import sha256
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "pipeline"))
import vitarecomp as vr
import packs
from vitadecrypt.game import convert_game

TITLE = "PCSE00011"
GAME_ID = "UP0101-PCSE00011_00-SILENTHILLBOOKOM"
ADDON = "SILENTHILLBOOKD1"
DLC_ID = "UP0101-PCSE00011_00-" + ADDON
DLC_HASH = "06a0d3a765df8dbd2106d709cfe9e19a01cd318b02fd5235c43d19da0c36b582"


def find_copy(folder, kind):
    root = Path(folder).resolve()
    if kind == "addon":
        paths = [root, root / ADDON, root / TITLE / ADDON]
        paths += [root / sub / TITLE / ADDON for sub in ("dlc", "addcont", "ux0/addcont")]
        label = "US Expansion Pack (SILENTHILLBOOKD1)"
    else:
        paths = [root, root / TITLE]
        label = "US base game v1.00" if kind == "game" else "US update v1.01"
    for path in paths:
        info = packs.folder_identity(str(path))
        if not info:
            continue
        category, title, version, _, content = info
        if category != kind or title != TITLE:
            continue
        if kind == "addon":
            if content == DLC_ID and (path / "data.dat").is_file():
                return path
        elif (version == ("1.00" if kind == "game" else "1.01") and content == GAME_ID
              and (path / "eboot.bin").is_file()):
            return path
    raise ValueError(f"Choose the {label} folder for {TITLE}, including sce_sys/param.sfo.")


def dlc_license(folder, explicit=None):
    if explicit:
        choices = [Path(explicit)]
    else:
        choices = [folder / "sce_sys/package/work.bin"]
        choices.extend(folder.glob("*.rif"))
        # The add-on and license trees can be siblings in a Vita backup.
        if folder.parent.name == TITLE and folder.parent.parent.name.lower() in ("dlc", "addcont"):
            backup = folder.parents[2]
            for sub in ("license/addcont", "nodrm/addcont", "nonpdrm/license/addcont"):
                choices.extend((backup / sub / TITLE / ADDON).glob("*.rif"))
    for file in choices:
        if file.is_file() and packs.licence_content_id(str(file)) == DLC_ID:
            return file.resolve()
    raise ValueError("Select your matching Expansion Pack license (.rif or work.bin).")


def select(game, patch=None, dlc=None, license_file=None):
    if dlc and not patch:
        raise ValueError("The Expansion Pack requires the US v1.01 update. Select the patch or clear DLC.")
    if license_file and not dlc:
        raise ValueError("Select the Expansion Pack folder or clear the DLC license.")
    base = find_copy(game, "game")
    update = find_copy(patch, "update") if patch else None
    addon = find_copy(dlc, "addon") if dlc else None
    return base, update, addon, dlc_license(addon, license_file) if addon else None


def prepare_dlc(folder, license_file, destination):
    # Only the player's verified data file belongs in the portable mount.
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        info = convert_game(str(folder), tmp, license_path=str(license_file))
        data = (Path(tmp) / "data.dat").read_bytes()
        if info.content_id != DLC_ID or sha256(data).hexdigest() != DLC_HASH:
            raise ValueError("Expansion Pack data did not match the US release. Check your backup.")
        destination.write_bytes(data)


def install(game, patch=None, dlc=None, license_file=None):
    base, update, addon, license_path = select(game, patch, dlc, license_file)
    work = Path(vr.DUMP) / "decrypted" / TITLE
    work.mkdir(parents=True, exist_ok=True)
    marker = work / "expansion.dat"
    marker.unlink(missing_ok=True)
    if addon:
        prepare_dlc(addon, license_path, marker)
    versions = vr.packconf.read(str(ROOT / "packs" / TITLE / "pack.toml"))[1]
    for folder, mount, version in [(base, "app0", "1.00"), (update, "patch0", "1.01")]:
        if not folder:
            # A retry can reuse setup's temporary library after a failed build.
            vr.rmtree(str(work / mount))
            continue
        vr.run(vr.SELF + ["add", str(folder), "--no-build"])
        if vr.sha256(str(work / mount / "eboot.bin.elf")) != versions[version]["sha256"]:
            raise ValueError(f"Unexpected executable for {TITLE} v{version}. Check your backup.")
    vr.run(vr.SELF + ["import", TITLE])
    expected = "1.01" if update else "1.00"
    if (work / "version").read_text().strip() != expected:
        raise ValueError(f"Import did not select the requested game version {expected}.")
    print(f"Selected {TITLE} v{expected}, Expansion Pack {'enabled' if addon else 'off'}.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game")
    parser.add_argument("--patch")
    parser.add_argument("--dlc")
    parser.add_argument("--dlc-license", dest="license_file")
    args = parser.parse_args()
    try:
        install(**vars(args))
    except (OSError, ValueError) as error:
        sys.exit(str(error))
