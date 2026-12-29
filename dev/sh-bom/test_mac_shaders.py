"""Exercise both launcher paths with a disposable stand-in for game_host."""
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as folder:
    game = Path(folder) / "Game"
    game.mkdir()
    host = game / "game_host"
    host.write_text('#!/bin/sh\necho "$RECOMP_SHADER_PREDICT,$RECOMP_SHADER_PREP,$RECOMP_SHADER_LOADER"\n')
    host.chmod(0o755)
    config = game / "launch.cfg"
    original = "exe=game_host\nenv=RECOMP_SHADER_PREDICT=0\n"
    config.write_text(original)
    for mode, expected in [("--prebuild-shaders", "1,2,1"), ("--play", "0,,")]:
        subprocess.run([sys.argv[1], "--root", folder, mode], check=True, timeout=10,
                       env={"PATH": "/usr/bin:/bin", "HOME": folder})
        result = (game / "session.log").read_text().strip()
        assert result == expected, result
        assert config.read_text() == original
        print(mode, "OK")
