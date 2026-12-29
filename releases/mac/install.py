"""Offline Apple Silicon setup from the player's prepared folders."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

if sys.version_info < (3, 11):
    sys.exit("Setup requires Python 3.11 or newer.")

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "releases"))
sys.path.insert(0, str(ROOT / "pipeline"))
from prepared_content import ADDON, DLC_HASH, sha256
import packconf

TITLES = ("PCSE00011", "PCSB00115")
FIRMWARE = ("os0/us/libgpu_es4.suprx.elf", "os0/us/libgxm_es4.suprx.elf",
            "vs0/sys/external/libscemp4.suprx.elf")


def prepare(firmware, title, base, patch, expansion, dump):
    if title not in TITLES:
        raise ValueError("Choose the US or European game")
    if expansion and not patch:
        raise ValueError("Expansion requires 1.01")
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
                shutil.copyfile(file, work / "expansion.dat")
                break
        else:
            raise ValueError("Choose a matching prepared Expansion Pack")
    print("STEP 1", flush=True)
    for rel in FIRMWARE:
        dest = dump / "firmware/vita3k" / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(firmware / rel, dest)
    print("STEP 2", flush=True)
    # Merge case-insensitively in staging, never modifying the source folders.
    names = {}
    for folder in (base, patch):
        if not folder:
            continue
        for src in folder.rglob("*"):
            if src.is_symlink():
                raise ValueError("Choose a game folder without symbolic links")
            if not src.is_file() or src.name == ".DS_Store":
                continue
            dest = work / "app0"
            for component in src.relative_to(folder).parts:
                dest = names.setdefault((dest, component.casefold()), dest / component)
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src, dest)
    for module in ("libc", "libfios2", "libult"):
        if not (work / "app0/sce_module" / (module + ".suprx.elf")).is_file():
            raise ValueError(f"Missing game module {module}.suprx.elf")
    return work


def publish(stage, target, app, version):
    game = stage / "Game"
    (game / "build-version.txt").write_text(version.strip() + "\n")
    for file in ("settings.ini", "display.cfg"):
        if (target / "Game" / file).is_file():
            shutil.copy2(target / "Game" / file, game / file)
    textures = target / "Textures"
    textures.mkdir(exist_ok=True)
    for file in ("textures.py", "hd_delta.py"):
        shutil.copy2(ROOT / "releases" / file, textures / file)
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


def install(firmware, target, title, base, patch, expansion, app):
    target = target.resolve()
    for source in (firmware, base, patch, expansion):
        if source and (target.is_relative_to(source.resolve()) or source.resolve().is_relative_to(target)):
            raise ValueError("Choose an installation folder separate from your source folders")
    target.mkdir(parents=True, exist_ok=True)
    old = target / "Game"
    if old.is_symlink() or (old.exists() and not (old / "launch.cfg").is_file()):
        raise ValueError("Choose a new installation folder")
    if any((target / name).is_symlink() for name in ("Textures", "Saves", "Book of Memories.app")):
        raise ValueError("Select a portable folder with local app, textures and saves")
    with tempfile.TemporaryDirectory(dir=target, prefix=".mac-build-") as temp:
        stage = Path(temp)
        dump = stage / "dump"
        work = prepare(firmware, title, base, patch, expansion, dump)
        env = dict(os.environ, ATIV_DUMP=str(dump), ATIV_MAC_TOOLCHAIN=str(ROOT / "toolchain"),
                   PYTHONPATH=str(ROOT / "vendor"), PYTHONDONTWRITEBYTECODE="1",
                   PYTHONUNBUFFERED="1", RECOMP_CPU="generic")
        def run(script, *args):
            subprocess.run([sys.executable, str(ROOT / script), *args], check=True, env=env, cwd=ROOT)
        for step, command in [(2,"import"), (3,"analyze"), (3,"recompile"), (4,"build")]:
            print("STEP", step, flush=True)
            run("pipeline/vitarecomp.py", command, title)
        print("STEP 5", flush=True)
        if patch:
            (work / "app0").rename(work / "app0_patched")
        run("releases/make_portable.py", str(stage), title)
        publish(stage, target, app, (ROOT / "version.txt").read_text())


if __name__ == "__main__":
    firmware, target, title, base, patch, expansion, app = sys.argv[1:]
    try:
        install(Path(firmware), Path(target), title, Path(base),
                Path(patch) if patch else None, Path(expansion) if expansion else None, Path(app))
    except (ValueError, OSError) as error:
        sys.exit(f"Setup error: {error}")
