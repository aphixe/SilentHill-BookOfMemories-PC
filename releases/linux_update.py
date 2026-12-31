"""Linux incremental builds. Keep only generated code and compiler outputs locally."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import sys
import tempfile
from types import SimpleNamespace

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "pipeline"))
import vitarecomp


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1048576), b""):
            h.update(block)
    return h.hexdigest()


def inputs(target, title):
    paths = [ROOT / "packs" / title / "pack.toml", ROOT / "runtime/build.py",
             ROOT / "pipeline/vitarecomp.py", ROOT / "toolchain/zig/zig"]
    paths += sorted(p for folder in ("recompiler", "toolchain/SDL3/include", "third_party/imgui")
                    for p in (ROOT / folder).rglob("*") if p.is_file() and p.suffix != ".pyc")
    game = target / "Game"
    result = {str(p.relative_to(ROOT)): digest(p) for p in paths}
    for p in [game / "fs/app0/eboot.bin.elf", game / "launch.cfg", *game.glob("*.img")]:
        result[p.name] = digest(p)
    result["cpu"] = os.environ["RECOMP_CPU"]
    return result


def save(target, g):
    cache = target / ".book-build"
    out = Path(g.OUT)
    with tempfile.TemporaryDirectory(dir=target) as tmp:
        stage = Path(tmp) / "next"
        stage.mkdir()
        for p in out.iterdir():
            if p.is_file() and p.suffix in (".c", ".h"):
                shutil.copy2(p, stage / p.name)
            elif p.is_dir() and p.name.startswith("obj_lt"):
                shutil.copytree(p, stage / p.name)
        if not (stage / "game.c").exists() or not list(stage.glob("obj_lt*/game.o")):
            raise ValueError("Missing compiler output")
        meta = dict(title=g.T, env=g.RUN_ENV, addresses=g.GAME_ADDRS, modules=g.MODS,
                    inputs=inputs(target, g.T),
                    files={str(p.relative_to(stage)):digest(p) for p in stage.rglob("*") if p.is_file()})
        (stage / "manifest.json").write_text(json.dumps(meta))
        if cache.exists():
            if not (cache / "manifest.json").is_file():
                raise ValueError("Unexpected build folder")
            cache.rename(Path(tmp) / "old")
        try:
            stage.rename(cache)
        except OSError:
            if (Path(tmp) / "old").exists():
                (Path(tmp) / "old").rename(cache)
            raise
    print("Saved Linux update cache.")


def update(target):
    cache = target / ".book-build"
    game = target / "Game"
    meta = json.loads((cache / "manifest.json").read_text())
    title = meta["title"]
    if title not in ("PCSB00115", "PCSE00011") or inputs(target, title) != meta["inputs"]:
        sys.exit("Build inputs changed. Use full setup with the original game and firmware.")
    out = ROOT / "dump/decrypted" / title / "recomp"
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    for name, expected in meta["files"].items():
        if Path(name).is_absolute() or ".." in Path(name).parts or digest(cache / name) != expected:
            sys.exit("Damaged build cache. Run full setup.")
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(cache / name, out / name)
    g = SimpleNamespace(T=title, PACK=title, OUT=str(out), BASE="game", EXE="game_host",
                        windows=False, MODS=meta["modules"], GAME_ADDRS=meta["addresses"], RUN_ENV=meta["env"])
    print("Reusing compiled game and firmware modules. Checking runtime changes...")
    vitarecomp.cmd_build(g, "build")
    if not (out / "game_host").is_file():
        sys.exit("Linking failed. Your installed game was left unchanged.")
    # Publish only after compilation and linking succeed. Never replace content or settings.
    for src, name in [(out / "libSDL3.so.0", "libSDL3.so.0"),
                      (ROOT / "packs" / title / "shaders.txt", "shaders.txt"),
                      (out / "game_host", "game_host"), (ROOT / "version.txt", "build-version.txt")]:
        shutil.copy2(src, out / "publish.tmp")
        os.replace(out / "publish.tmp", game / name)
    save(target, g)


if __name__ == "__main__":
    update(Path(sys.argv[1]))
