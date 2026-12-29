"""Offline Apple Silicon setup from the player's prepared regional ZIPs."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import zipfile

if sys.version_info < (3, 11):
    sys.exit("Setup requires Python 3.11 or newer.")

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "releases"))
sys.path.insert(0, str(ROOT / "pipeline"))
from prepared_content import ADDON, DLC_HASH, sha256
import packconf

TITLES = {"US": "PCSE00011", "EU": "PCSB00115"}


def prepare(folder, region, version, expansion, dump):
    title = TITLES[region]
    if version not in ("100", "101") or (expansion and version != "101"):
        raise ValueError("Expansion requires 1.01")
    work = dump / "decrypted" / title
    work.mkdir(parents=True)
    expected = packconf.read(str(ROOT / "packs" / title / "pack.toml"))[1]
    with zipfile.ZipFile(folder / f"Mac-{region}-{version}-private.zip") as z:
        elf = z.read("fs/app0/eboot.bin.elf")
        if sha256(elf).hexdigest() != expected["1." + version[1:]]["sha256"]:
            raise ValueError("Wrong game region or version")
        print("STEP 1", flush=True)
        for item in z.infolist():
            if not item.filename.startswith(("fs/app0/", "firmware/vita3k/")):
                continue
            if ".." in Path(item.filename).parts:
                raise ValueError("Invalid path in backup")
            z.extract(item, dump)
    (dump / "fs/app0").rename(work / "app0")
    print("STEP 2", flush=True)
    if expansion:
        with zipfile.ZipFile(folder / f"Mac-{region}-Expansion-101-private.zip") as z:
            data = z.read(f"fs/addcont0/{ADDON}/data.dat")
            if sha256(data).hexdigest() != DLC_HASH:
                raise ValueError("Expansion verification failed")
            (work / "expansion.dat").write_bytes(data)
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


def install(source, target, region, version, expansion, app):
    target.mkdir(parents=True, exist_ok=True)
    old = target / "Game"
    if old.is_symlink() or (old.exists() and not (old / "launch.cfg").is_file()):
        raise ValueError("Choose a new installation folder")
    if any((target / name).is_symlink() for name in ("Textures", "Saves", "Book of Memories.app")):
        raise ValueError("Select a portable folder with local app, textures and saves")
    if expansion and not (source / f"Mac-{region}-Expansion-101-private.zip").is_file():
        raise ValueError("Missing regional Expansion archive")
    title = TITLES[region]
    with tempfile.TemporaryDirectory(dir=target, prefix=".mac-build-") as temp:
        stage = Path(temp)
        dump = stage / "dump"
        work = prepare(source, region, version, expansion, dump)
        env = dict(os.environ, ATIV_DUMP=str(dump), ATIV_MAC_TOOLCHAIN=str(ROOT / "toolchain"),
                   PYTHONPATH=str(ROOT / "vendor"), PYTHONDONTWRITEBYTECODE="1",
                   PYTHONUNBUFFERED="1", RECOMP_CPU="generic")
        def run(script, *args):
            subprocess.run([sys.executable, str(ROOT / script), *args], check=True, env=env, cwd=ROOT)
        for step, command in [(2,"import"), (3,"analyze"), (3,"recompile"), (4,"build")]:
            print("STEP", step, flush=True)
            run("pipeline/vitarecomp.py", command, title)
        print("STEP 5", flush=True)
        if version == "101":
            (work / "app0").rename(work / "app0_patched")
        run("releases/make_portable.py", str(stage), title)
        publish(stage, target, app, (ROOT / "version.txt").read_text())


if __name__ == "__main__":
    source, target, region, version, expansion, app = sys.argv[1:]
    install(Path(source), Path(target), region, version, expansion == "1", Path(app))
