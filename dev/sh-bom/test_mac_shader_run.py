"""Run on a disposable, freshly installed Mac test copy with no shader cache."""
import os
from pathlib import Path
import re
import subprocess
import sys

root = Path(sys.argv[1]).resolve()
game = root / "Game"
launcher = root / "Book of Memories.app/Contents/MacOS/Book"
assert not (game / "shader_cache").exists(), "Use a new test install"
for run in ("cold", "cached"):
    env = dict(os.environ, RECOMP_SHOT_LAST="1200", RECOMP_SHOT="1200")
    subprocess.run([launcher, "--root", root, "--prebuild-shaders"], cwd=root,
                   env=env, timeout=1800, check=True)
    log = (game / "session.log").read_text(errors="replace")
    counts = re.search(r"queue empty, (\d+)/(\d+) processed", log)
    assert counts and counts[1] == counts[2] and int(counts[1]) > 0
    assert counts.end() < log.index("shader prep: resuming game") < log.index("frame 1200 shot")
    assert "SDL_CreateGPUShader failed" not in log
    # This game includes fragment programs outside the translator's supported subset.
    # Require every skipped variant to be accounted for and reported to the player.
    failed = int(re.search(r"(\d+) not translated", log)[1])
    if failed:
        assert f"shader prep: {failed} shader or pipeline builds skipped" in log
        assert failed <= 7, "New translation failures"
    print("Untranslated variants:", failed, flush=True)
    assert (game / "shot_01200.ppm").stat().st_size > 1024
    if run == "cached":
        assert "builds made last start" in log
    print(run, counts[0], "resumed and reached frame 1200", flush=True)
