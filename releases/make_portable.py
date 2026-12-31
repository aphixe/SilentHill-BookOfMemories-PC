#!/usr/bin/env python3
"""Publish a finished build from the temporary build folder into <target>/Game.
Standalone installs contain their own game files. Linked Mac installs retain links to the player's source files.
Linux keeps generated sources and object files for updates. Original firmware and licences are not cached. Saves and settings already there stay."""
import os, shutil, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "pipeline"))
os.environ.setdefault("PYTHONUTF8", "1")
import vitarecomp  # noqa: E402
sys.path.insert(0, HERE)
from pathlib import Path
from prepared_content import prepare_text, ADDON, DLC_HASH, sha256  # noqa: E402

TITLE = sys.argv[2] if len(sys.argv) > 2 else "PCSE00011"
if TITLE not in ("PCSE00011", "PCSB00115"):
    sys.exit("Unsupported game region")
target = os.path.abspath(sys.argv[1])
g = vitarecomp.Game(TITLE, "run")
patched = g.VERSION == "1.01"
# A prepared Mac import has already merged its update into app0.
content = os.path.join(g.W, "app0_patched" if patched and sys.platform != "darwin" else "app0")
addon = os.path.join(g.W, "expansion.dat")
if not os.path.isfile(os.path.join(content, "eboot.bin.elf")):
    sys.exit("The selected game files are missing. Please import the game again.")
if os.path.isfile(addon):
    with open(addon, "rb") as f:
        if not patched or sha256(f.read()).hexdigest() != DLC_HASH:
            sys.exit("The Expansion Pack requires v1.01 and a verified DLC backup.")
game = os.path.join(target, "Game")
saves = os.path.join(target, "Saves")
os.makedirs(game, exist_ok=True)
os.makedirs(saves, exist_ok=True)

# the program and what it loads
sdl = {"darwin": "libSDL3.0.dylib", "win32": "SDL3.dll"}.get(sys.platform, "libSDL3.so.0")
for f in [g.EXE, sdl, g.BASE + ".img"] + [m + ".img" for m in g.MODS]:
    shutil.copy2(os.path.join(g.OUT, f), os.path.join(game, f))

# Move the staged game folder, preserving its files or individual library links.
fs_dir = os.path.join(game, "fs")
os.makedirs(fs_dir, exist_ok=True)
old = os.path.join(fs_dir, "app0")
if os.path.isdir(old): vitarecomp.remove_tree(old)
shutil.move(content, old)
prepare_text(Path(old), Path(fs_dir))

# Update just this pack's file, including on a reinstall without the DLC.
mount = os.path.join(fs_dir, "addcont0", ADDON)
data = os.path.join(mount, "data.dat")
if os.path.isfile(addon):
    os.makedirs(mount, exist_ok=True)
    shutil.copy2(addon, data, follow_symlinks=sys.platform != "darwin")
elif os.path.isfile(data):
    os.remove(data)

# controls and the like. Kept on update. Not in Saves: a PC and a Steam Deck want different settings.
settings = os.path.join(game, "settings.ini")
if not os.path.isfile(settings):
    shutil.copy2(os.path.join(HERE, "default-settings.ini"), settings)
    # (a Steam Deck plays on its own screen, and has no easy Alt+Enter)
    if os.environ.get("SteamDeck") == "1" or "steamos" in (open("/etc/os-release").read().lower() if os.path.isfile("/etc/os-release") else ""):
        with open(settings, "a", encoding="utf-8", newline="\n") as f: f.write("fullscreen = 1\n")

# how to start it, for the launcher: everything relative to Game
shipped = os.path.join(vitarecomp.PACKS, g.PACK, "shaders.txt")
env = [w.split("=", 1) for w in (g.RUN_ENV or "").split() if "=" in w]
if os.path.isfile(shipped):
    shutil.copy2(shipped, os.path.join(game, "shaders.txt"))
    env.append(["RECOMP_SHADER_RECIPES_SHIPPED", "shaders.txt"])
env += [["RECOMP_MODULES", ",".join(m + ".img" for m in g.MODS)], ["RECOMP_TITLE", g.TITLE_ID], ["RECOMP_GAME_NAME", g.NAME],
        ["RECOMP_LOG", "0"], ["RECOMP_HITCH_LOG", "50"], ["RECOMP_STALL_PROF", "150"],
        ["RECOMP_WAIT_STATS", "60"], ["RECOMP_WAIT_SLOW_ONLY", "1"],  # #11: separate CPU, scheduler and renderer waits in slow menu logs
        ["RECOMP_FS", "fs"], ["RECOMP_SAVEDATA", "../Saves"], ["RECOMP_SETTINGS", "settings.ini"], ["RECOMP_PLAIN_TITLE", g.NAME]]
with open(os.path.join(game, "launch.cfg"), "w", encoding="utf-8", newline="\n") as f:
    f.write(f"exe={g.EXE}\n")
    for a in (g.BASE + ".img", g.entry(), "100000000000"): f.write(f"arg={a}\n")
    for k, v in env: f.write(f"env={k}={v}\n")

# licences, and what the two folders are
for name in ("LICENSE", "THIRD_PARTY.md"):
    shutil.copy2(os.path.join(ROOT, name), os.path.join(target, name))
with open(os.path.join(saves, "ABOUT SAVES.txt"), "w", encoding="utf-8") as f:
    f.write("Your Silent Hill: Book of Memories saves are in this folder.\n\n"
            "To keep them in step between machines, point Syncthing or a similar tool at this folder.\n"
            "Close the game on one machine and let the sync finish before you play on another.\n\n"
            "The launcher's Export and Import buttons make and restore a zip of this folder.\n"
            "Import keeps a copy of what it replaces in the Save Backups folder beside this one.\n")

# Use the game's build stamp so Setup can distinguish an updated launcher from an updated game.
stamp, installed_stamp = Path(g.OUT) / ".built_version", Path(game) / "build-version.txt"
if stamp.is_file():
    shutil.copy2(stamp, installed_stamp)
else:
    installed_stamp.unlink(missing_ok=True)

# Preserve the compiler cache separately before discarding the import workspace.
if sys.platform.startswith("linux") and os.environ.get("BOOK_INCREMENTAL"):
    import linux_update
    linux_update.save(Path(target), g)
vitarecomp.remove_tree(vitarecomp.DUMP)
print("portable folder ready:", target)
