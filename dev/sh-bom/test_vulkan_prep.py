"""Check startup logs from two explicit Vulkan preparations and one normal play."""
from pathlib import Path
import re
import sys

def check(path):
    log = Path(path).read_text(errors="replace")
    counts = re.search(r"queue empty, (\d+)/(\d+) processed", log)
    assert counts and counts[1] == counts[2] and int(counts[1]) > 0, path
    assert counts.end() < log.index("shader prep: resuming game") < log.index("shot: the last one asked"), path
    prediction = re.search(r"(\d+) not translated .*?; (\d+) pipelines in (\d+) states built, (\d+) warm already", log)
    assert prediction and int(prediction[2])+int(prediction[4]) > 0, path
    assert int(prediction[3]) == 1, path
    unsupported = int(prediction[1])
    skipped = re.search(r"shader prep: (\d+) shader or pipeline builds skipped", log)
    assert (int(skipped[1]) if skipped else 0) == unsupported * 2, path
    assert "SDL_CreateGPUShader failed" not in log, path
    print(path, counts[0], unsupported, "unsupported shader variants")
    return log

if __name__ == "__main__":
    cold, repeat, play = sys.argv[1:]
    check(cold)
    assert "builds made last start" in check(repeat)
    normal = Path(play).read_text(errors="replace")
    assert "shader prep: queue empty" not in normal and "shot: the last one asked" in normal
    print("Normal play passed")
