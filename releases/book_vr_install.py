"""Install the optional Windows VR viewer and its isolated launcher runtime."""

import shutil
from pathlib import Path


def install_vr(setup: Path, target: Path, enabled: bool):
    source = setup / "tools/book-vr"
    config = target / "Game/book-vr.cfg"
    if not enabled or not (source / "BookOfMemoriesVR.exe").is_file():
        config.unlink(missing_ok=True)
        return

    vr = target / "VR"
    vr.mkdir(exist_ok=True)
    for name in ("BookOfMemoriesVR.exe", "book_vr_launch.py", "Book of Memories VR.ico",
                 "OpenXR-LICENSE.txt", "OpenXR-NOTICES.txt"):
        shutil.copy2(source / name, vr / name)

    # Setup is removed after installation. Keep a separate Python runtime for
    # the VR launcher rather than depending on a system Python or its modules.
    bundled = setup / "python"
    python = vr / "python"
    python.mkdir(exist_ok=True)
    for name in ("python.exe", "pythonw.exe", "python3.dll", "vcruntime140.dll",
                 "vcruntime140_1.dll", "LICENSE.txt"):
        shutil.copy2(bundled / name, python / name)
    for library in bundled.glob("python[0-9][0-9][0-9]*.dll"):
        shutil.copy2(library, python / library.name)
        (python / library.with_suffix("._pth").name).write_text(".\nLib\nDLLs\n", encoding="ascii")
    shutil.copytree(bundled / "Lib", python / "Lib", dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("__pycache__", "site-packages", "test", "tests", "ensurepip"))
    shutil.copytree(bundled / "DLLs", python / "DLLs", dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns("*.pdb", "_test*", "_ctypes_test.*"))
    config.write_text("VR/python/pythonw.exe\nVR/book_vr_launch.py\n", encoding="ascii")
