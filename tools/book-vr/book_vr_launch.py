"""OpenXR launch options for the existing local game install."""
from contextlib import contextmanager
import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import json
import re
import shutil
import subprocess
import sys
import argparse
import tempfile
import time
import uuid
import winreg

kernel = ctypes.WinDLL("kernel32", use_last_error=True)
kernel.CreateEventW.argtypes = (ctypes.c_void_p, wintypes.BOOL, wintypes.BOOL, wintypes.LPCWSTR)
kernel.CreateEventW.restype = wintypes.HANDLE
kernel.CreateMutexW.argtypes = (ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR)
kernel.CreateMutexW.restype = wintypes.HANDLE
kernel.SetEvent.argtypes = (wintypes.HANDLE,)
kernel.CloseHandle.argtypes = (wintypes.HANDLE,)

FOLDER = Path(__file__).resolve().parent
VIEWER = FOLDER / "BookOfMemoriesVR.exe"
ICON = FOLDER / "Book of Memories VR.ico"
SHORTCUT_NAME = "Silent Hill - Book of Memories VR.lnk"
STEAM_SHORTCUT_NAME = "Silent Hill - Book of Memories SteamVR.lnk"
RUNTIMES = {"virtual-desktop": "Virtual Desktop", "steamvr": "SteamVR"}
MANIFEST = Path(os.environ.get("ProgramW6432", os.environ["ProgramFiles"])) / (
    "Virtual Desktop Streamer/OpenXR/virtualdesktop-openxr.json"
)

def show_error(message):
    ctypes.windll.user32.MessageBoxW(None, str(message), "Book of Memories", 0x10)

def steamvr_manifest():
    # OpenVR records the active installation, including installations on other drives.
    paths_file = Path(os.environ["LOCALAPPDATA"]) / "openvr/openvrpaths.vrpath"
    try:
        openvr_paths = json.loads(paths_file.read_text(encoding="utf-8-sig"))
        for path in openvr_paths.get("runtime", []):
            manifest = Path(path) / "steamxr_win64.json"
            if manifest.is_file():
                return manifest
    except (OSError, ValueError, TypeError, AttributeError):
        pass

    steam_folders = []
    for hive, key, name in ((winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam", "SteamPath"),
                            (winreg.HKEY_LOCAL_MACHINE, r"Software\Valve\Steam", "InstallPath"),
                            (winreg.HKEY_LOCAL_MACHINE, r"Software\WOW6432Node\Valve\Steam", "InstallPath")):
        try:
            with winreg.OpenKey(hive, key) as steam:
                steam_folders.append(Path(winreg.QueryValueEx(steam, name)[0]))
        except OSError:
            continue
    steam_folders.append(Path(os.environ.get("ProgramFiles(x86)", os.environ["ProgramFiles"])) / "Steam")
    for steam in dict.fromkeys(steam_folders):
        libraries = [steam]
        try:
            vdf = (steam / "steamapps/libraryfolders.vdf").read_text(encoding="utf-8-sig")
            libraries.extend(Path(re.sub(r'\\([\\"])', r'\1', path)) for path in
                             re.findall(r'^\s*"path"\s*"((?:\\.|[^"\\])*)"', vdf, re.MULTILINE))
        except (OSError, UnicodeError):
            pass
        for library in libraries:
            manifest = library / "steamapps/common/SteamVR/steamxr_win64.json"
            if manifest.is_file():
                return manifest
    raise RuntimeError("SteamVR was not found. Install SteamVR from your Steam library, then start it from the Virtual Desktop menu.")

def runtime_manifest(runtime):
    if runtime == "steamvr":
        return steamvr_manifest()
    if MANIFEST.is_file():
        return MANIFEST
    raise RuntimeError("Install Virtual Desktop Streamer to use the Virtual Desktop VR mode.")

@contextmanager
def game_session():
    handle = kernel.CreateMutexW(None, False, r"Local\BookOfMemories-Local-Installed")
    error = ctypes.get_last_error()
    if not handle:
        raise ctypes.WinError(error)
    try:
        if error == 183:
            raise RuntimeError("Book of Memories is already open. Close it before starting another session.")
        yield handle
    finally:
        kernel.CloseHandle(handle)

def create_shortcut(install, destination=None, *, runtime="virtual-desktop"):
    """Use Windows' Desktop known folder, including when it is redirected."""
    script = """
$ErrorActionPreference = 'Stop'
$folder = $env:BOM_SHORTCUT_FOLDER
if (!$folder) { $folder = [Environment]::GetFolderPath('DesktopDirectory') }
$shell = New-Object -ComObject WScript.Shell
$link = $shell.CreateShortcut((Join-Path $folder $env:BOM_SHORTCUT_NAME))
$link.TargetPath = $env:BOM_PYTHONW
$link.Arguments = '"' + $env:BOM_PLAY_SCRIPT + '" --install "' + $env:BOM_INSTALL + '" --runtime ' + $env:BOM_RUNTIME
$link.WorkingDirectory = $env:BOM_LOCAL
$link.IconLocation = $env:BOM_VR_ICON + ',0'
$link.Description = 'Play Book of Memories with ' + $env:BOM_RUNTIME_NAME
$link.Save()
"""
    env = dict(os.environ, BOM_SHORTCUT_FOLDER=str(destination or ""),
               BOM_SHORTCUT_NAME=STEAM_SHORTCUT_NAME if runtime == "steamvr" else SHORTCUT_NAME,
               BOM_RUNTIME=runtime, BOM_RUNTIME_NAME=RUNTIMES[runtime],
               BOM_PYTHONW=str(Path(sys.executable).with_name("pythonw.exe")),
               BOM_PLAY_SCRIPT=str(Path(__file__).resolve()), BOM_LOCAL=str(FOLDER),
               BOM_INSTALL=str(install),
               BOM_VR_ICON=str(ICON))
    subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", script],
                   env=env, capture_output=True, text=True, check=True,
                   creationflags=subprocess.CREATE_NO_WINDOW)

@contextmanager
def viewer(capture_folder=None, *, live_folder=None, runtime="virtual-desktop", layout_folder=None):
    manifest = runtime_manifest(runtime) if capture_folder is None else None
    if not VIEWER.is_file():
        raise RuntimeError("The Book of Memories VR build is missing.")
    name = rf"Local\BookMemoriesVR-{uuid.uuid4().hex}"
    stop = kernel.CreateEventW(None, True, False, name + ".stop")
    if not stop:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        with tempfile.TemporaryDirectory(prefix="book-vr-", dir=FOLDER) as session:
            directory = capture_folder or live_folder or Path(session)
            log = directory / "viewer.log" if capture_folder or live_folder else FOLDER / "vr-viewer.log"
            env = dict(os.environ)
            if manifest is not None:
                env["XR_RUNTIME_JSON"] = str(manifest)
            args = [VIEWER, name, directory, live_folder or layout_folder or FOLDER]
            if capture_folder is not None:
                args.append("--capture-test")
            if live_folder is not None:
                env["BOOK_VR_TEST_TRACE"] = "1"
            with log.open("wb") as output:
                process = subprocess.Popen(args, env=env, cwd=FOLDER, stdout=output,
                                           stderr=subprocess.STDOUT,
                                           creationflags=subprocess.CREATE_NO_WINDOW)
                try:
                    deadline = time.monotonic() + 35
                    while not (directory / "ready").exists():
                        if process.poll() is not None:
                            details = log.read_text(errors="replace").strip()
                            message = details.splitlines()[-1] if details else f"{RUNTIMES[runtime]} could not start."
                            if runtime == "steamvr":
                                message += " Start SteamVR from the Virtual Desktop menu and wait for it to recognize the headset."
                            raise RuntimeError(message)
                        if time.monotonic() >= deadline:
                            raise RuntimeError(f"{RUNTIMES[runtime]} did not start in time. Check that the headset is connected and try again.")
                        time.sleep(.06)
                    yield name, process
                finally:
                    kernel.SetEvent(stop)
                    try:
                        process.wait(timeout=4)
                    except subprocess.TimeoutExpired:
                        process.terminate()
                        process.wait()
    finally:
        kernel.CloseHandle(stop)

def launch(install, runtime="virtual-desktop", copy_save=False):
    game = install / "Game"
    config = (game / "launch.cfg").read_text(encoding="utf-8").splitlines()
    exe = next((line[4:] for line in config if line.startswith("exe=")), "")
    args = [line[4:] for line in config if line.startswith("arg=")]
    options = dict(line[4:].split("=", 1) for line in config if line.startswith("env="))
    if len(args) < 3 or options.get("RECOMP_TITLE") != "PCSE00011" or args[1] != "81211a80":
        raise RuntimeError("This VR build requires the installed US v1.01 game.")
    if not exe or Path(exe).name != exe or not (game / exe).is_file():
        raise RuntimeError("The installed game executable is missing. Run Setup again.")
    for key in ("RECOMP_FS", "RECOMP_SAVEDATA", "RECOMP_SHADER_RECIPES_SHIPPED"):
        options[key] = str((game / options[key]).resolve())
    options["RECOMP_MODULES"] = ",".join(
        str((game / name).resolve()) for name in options["RECOMP_MODULES"].split(",")
    )
    with game_session() as session_lock:
        work = install / "VR"
        if runtime == "steamvr":
            work /= "SteamVR"
        if copy_save:
            work = Path(tempfile.mkdtemp(prefix=f"{runtime}-save-test-", dir=FOLDER))
            copied_save = work / "Saves"
            if Path(options["RECOMP_SAVEDATA"]).is_dir():
                shutil.copytree(options["RECOMP_SAVEDATA"], copied_save)
            else:
                copied_save.mkdir()
            options["RECOMP_SAVEDATA"] = str(copied_save)
            print(f"Using copied save at {copied_save}", flush=True)
        work.mkdir(parents=True, exist_ok=True)
        settings = work / "settings.ini"
        if not settings.exists():
            shutil.copy2(game / options["RECOMP_SETTINGS"], settings)
        display = work / "display.cfg"
        if not display.exists():
            display.write_text("1280x720\n", encoding="ascii")
        env = dict(os.environ)
        env.update(options)
        if env.get("RECOMP_SHADER_PREP") == "2":
            env["RECOMP_SHADER_PREDICT"] = "1"
        # SteamVR and isolated save tests have their own working directories.
        textures = install / "Textures"
        env.pop("BOM_TEXTURES", None)
        if (textures / "enabled").is_file() and (textures / "Current/ready").is_file():
            env["BOM_TEXTURES"] = str((textures / "Current").resolve())
        if copy_save:
            env["SDL_AUDIO_DRIVER"] = "dummy"
        env.update(RECOMP_SETTINGS=str(settings),
                   RECOMP_GPU_PRESENT_NOSYNC="1", RECOMP_FSR="0", SDL_GPU_DRIVER="vulkan",
                   RECOMP_RENDER_SCALE=env.get("RECOMP_RENDER_SCALE", "2"))
        log = work / "session.log"
        if log.exists():
            log.replace(work / "session.prev.log")
        layout = work if runtime == "steamvr" or copy_save else None
        with viewer(runtime=runtime, live_folder=work if copy_save else None,
                    layout_folder=layout) as (channel, _), log.open("wb") as output:
            env["RECOMP_BOOK_VR_CHANNEL"] = channel
            startup = subprocess.STARTUPINFO(lpAttributeList={"handle_list": [session_lock]})
            os.set_handle_inheritable(session_lock, True)
            try:
                process = subprocess.Popen([game / exe, game / args[0], *args[1:]], cwd=work, env=env,
                                           stderr=output, stdout=output, startupinfo=startup,
                                           creationflags=subprocess.CREATE_NO_WINDOW)
            finally:
                os.set_handle_inheritable(session_lock, False)
            return process.wait()

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--desktop-shortcut", action="store_true")
    parser.add_argument("--runtime", choices=RUNTIMES, default="virtual-desktop")
    parser.add_argument("--copy-save", action="store_true")
    args = parser.parse_args()
    try:
        if args.desktop_shortcut:
            create_shortcut(args.install.resolve(), runtime=args.runtime)
            raise SystemExit(0)
        raise SystemExit(launch(args.install.resolve(), args.runtime, args.copy_save))
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.CalledProcessError) as error:
        print(str(error), flush=True)
        if not args.desktop_shortcut:
            show_error(error)
        raise SystemExit(1)
