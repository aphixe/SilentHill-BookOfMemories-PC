"""Offline Apple Silicon setup from the player's prepared folders."""
import os
from pathlib import Path
import shutil
import subprocess
import sys

if sys.version_info < (3, 11):
    sys.exit("Setup requires Python 3.11 or newer.")

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "releases"))
sys.path.insert(0, str(ROOT / "pipeline"))
from prepared_content import ADDON, DLC_HASH, sha256
import packconf

BASE_CONTENT_IDS = {
    "PCSE00011": b"UP0101-PCSE00011_00-SILENTHILLBOOKOM",
    "PCSB00115": b"EP0101-PCSB00115_00-SILENTHILLBOOKOM",
}
TITLES = tuple(BASE_CONTENT_IDS)
FIRMWARE = ("os0/us/libgpu_es4.suprx.elf", "os0/us/libgxm_es4.suprx.elf",
            "vs0/sys/external/libscemp4.suprx.elf")


def check_base_license(path, content_id):
    if not path or not path.is_file():
        raise ValueError("Choose your own base game license file (.rif or work.bin)")
    with path.open("rb") as license_file:
        if os.fstat(license_file.fileno()).st_size not in (512, 1024):
            raise ValueError("Choose a Vita base game license file (.rif or work.bin)")
        # Only the content ID is needed to check that the file matches the selected game.
        license_file.seek(16)
        if license_file.read(48).rstrip(b"\0") != content_id:
            raise ValueError("The base game license does not match the selected game region")


def firmware_modules(folder):
    if not folder.is_dir():
        raise ValueError("Choose a Vita firmware folder containing os0 and vs0")
    modules = {}
    for rel in FIRMWARE:
        elf = folder / rel
        candidates = (elf, elf.with_suffix(""))
        for file in candidates:
            if not file.is_file():
                continue
            with file.open("rb") as stream:
                header = stream.read(52)
            if (len(header) == 52 and header.startswith(b"\x7fELF\x01\x01\x01")
                    and header[18:20] == b"\x28\x00"):
                modules[rel] = file
                break
        else:
            name = str(Path(rel).with_suffix(""))
            raise ValueError(f"Firmware folder needs {name} as a 32-bit ARM ELF module")
    return modules


def prepare(firmware, title, base, patch, expansion, dump, base_license, linked=False):
    if title not in TITLES:
        raise ValueError("Choose the US or European game")
    check_base_license(base_license, BASE_CONTENT_IDS[title])
    modules = firmware_modules(firmware)
    if expansion and not patch:
        raise ValueError("Expansion requires 1.01")
    if linked:
        print("Using links to the selected game files. Keep the source folders available.")
    expected = packconf.read(str(ROOT / "packs" / title / "pack.toml"))[1]
    for folder, version in ((base, "1.00"), (patch, "1.01")):
        if not folder:
            continue
        elf = folder / "eboot.bin.elf"
        if not elf.is_file() or sha256(elf.read_bytes()).hexdigest() != expected[version]["sha256"]:
            raise ValueError(f"Expected {title} {version} eboot.bin.elf")
    work = dump / "decrypted" / title
    work.mkdir(parents=True)
    if expansion:
        for path in (Path(), Path(ADDON), Path(title)/ADDON, Path("dlc")/title/ADDON,
                     Path("addcont")/title/ADDON, Path("ux0/addcont")/title/ADDON):
            file = expansion / path / "data.dat"
            if file.is_file() and file.stat().st_size == 13 and sha256(file.read_bytes()).hexdigest() == DLC_HASH:
                if linked:
                    (work / "expansion.dat").symlink_to(file.resolve())
                else:
                    shutil.copyfile(file, work / "expansion.dat")
                break
        else:
            raise ValueError("Choose a matching prepared Expansion Pack")
    for rel, module in modules.items():
        dest = dump / "firmware/vita3k" / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(module, dest)
    print("Prepared the required Vita firmware modules.")
    # Merge case-insensitively in staging, never modifying the source folders.
    license_path = base_license.resolve()
    names = {}
    for folder in (base, patch):
        if not folder:
            continue
        folder = folder.resolve()
        for src in folder.rglob("*"):
            if src.is_symlink():
                raise ValueError("Choose a game folder without symbolic links")
            if not src.is_file() or src.name == ".DS_Store":
                continue
            if src.suffix.lower() == ".rif" or src.name.lower() == "work.bin" or src == license_path:
                continue
            dest = work / "app0"
            for component in src.relative_to(folder).parts:
                dest = names.setdefault((dest, component.casefold()), dest / component)
            dest.parent.mkdir(parents=True, exist_ok=True)
            if linked and src.suffix.lower() != ".elf":
                if dest.is_symlink():
                    dest.unlink()
                dest.symlink_to(src)
            else:
                shutil.copyfile(src, dest)
    for module in ("libc", "libfios2", "libult"):
        if not (work / "app0/sce_module" / (module + ".suprx.elf")).is_file():
            raise ValueError(f"Missing game module {module}.suprx.elf")
    return work


def publish(stage, target, app, version, linked=False):
    game = stage / "Game"
    (game / "build-version.txt").write_text(version.strip() + "\n")
    if linked:
        (game / "library-linked").touch()
    for file in ("settings.ini", "display.cfg"):
        if (target / "Game" / file).is_file():
            shutil.copy2(target / "Game" / file, game / file)
    textures = target / "Textures"
    textures.mkdir(exist_ok=True)
    shutil.copytree(stage / "Saves", target / "Saves", dirs_exist_ok=True)
    for file in ("LICENSE", "THIRD_PARTY.md"):
        shutil.copy2(stage / file, target / file)
    launcher = target / "Book of Memories.app"
    if app.resolve() != launcher.resolve():
        if launcher.exists() and not (launcher / "Contents/MacOS/Book").is_file():
            raise ValueError("Choose a folder without another app of this name")
        shutil.copytree(app, stage / launcher.name, symlinks=True)
        subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", stage / launcher.name], check=True)
        if launcher.exists():
            launcher.rename(stage / "old.app")
        try:
            (stage / launcher.name).rename(launcher)
        except Exception:
            if (stage / "old.app").exists():
                (stage / "old.app").rename(launcher)
            raise
    old = target / "Game"
    if old.exists():
        if not (old / "launch.cfg").is_file() or old.is_symlink():
            raise ValueError("Choose a new installation folder")
        old.rename(stage / "previous")
    try:
        game.rename(old)
    except Exception:
        if (stage / "previous").exists():
            (stage / "previous").rename(old)
        raise
    # Keep artwork enabled on a rebuild of the same regional release.
    if (stage / "previous").exists():
        previous = stage / "previous/fs/app0/eboot.bin.elf"
        current = old / "fs/app0/eboot.bin.elf"
        if not previous.is_file() or previous.read_bytes() != current.read_bytes():
            (textures / "enabled").unlink(missing_ok=True)
            print("Region or version changed. Import the full HD ZIP again under Artwork.")


def validate_target(target, firmware, base, patch, expansion, base_license):
    target = target.resolve()
    for source in (firmware, base, patch, expansion, base_license):
        if source and (target.is_relative_to(source.resolve()) or source.resolve().is_relative_to(target)):
            raise ValueError("Choose an installation folder separate from your input files and folders")
    target.mkdir(parents=True, exist_ok=True)
    old = target / "Game"
    if old.is_symlink() or (old.exists() and not (old / "launch.cfg").is_file()):
        raise ValueError("Choose a new installation folder")
    if any((target / name).is_symlink() for name in ("Textures", "Saves", "Book of Memories.app")):
        raise ValueError("Select a portable folder with local app, textures and saves")


def main(action, target, *args):
    dump = Path(os.environ["ATIV_DUMP"])
    if action == "prepare":
        firmware, title, base, patch, expansion, license_path, *options = args
        base_license = Path(license_path) if license_path else None
        firmware, base = Path(firmware), Path(base)
        patch = Path(patch) if patch else None
        expansion = Path(expansion) if expansion else None
        validate_target(target, firmware, base, patch, expansion, base_license)
        prepare(firmware, title, base, patch, expansion, dump, base_license, linked=options == ["linked"])
    elif action == "publish":
        app, *options = args
        publish(dump.parent, target, Path(app), (ROOT / "version.txt").read_text(), linked=options == ["linked"])
    else:
        raise ValueError("Unknown Mac setup step")


if __name__ == "__main__":
    try:
        main(sys.argv[1], Path(sys.argv[2]), *sys.argv[3:])
    except (ValueError, OSError) as error:
        sys.exit(f"Setup error: {error}")
