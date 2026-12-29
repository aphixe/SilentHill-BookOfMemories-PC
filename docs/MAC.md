# Mac setup and maintenance

## Install and play

This experimental installer targets Apple Silicon on macOS 13 or later. Install Apple Command Line Tools if needed. Setup includes its own Python runtime and uses local folders. Allow at least 10 GB free per installation, plus space for optional HD artwork. The app is ad-hoc signed and has no Apple notarization.

1. Extract the installer ZIP and open **Book of Memories.app**. Choose a writable destination separate from your input folders.
2. Under **Vita firmware**, choose the prepared firmware folder containing both `os0` and `vs0`.
3. Under **Your game**, choose the prepared 1.00 game folder. The installer identifies US PCSE00011 or European PCSB00115 from `sce_sys/param.sfo`.
4. Under **Update and Expansion Pack**, optionally select the matching 1.01 update folder and the expansion folder. The expansion requires the matching update. Leave both blank for 1.00.
5. Choose the resolution and click **Install**. When the build finishes, choose **Play**. To add HD artwork, use **Artwork → Import texture ZIP** with the intact v3 pack.

### Supported inputs

The Mac build accepts already-decrypted folders. It cannot import encrypted backups, PUP files or licenses. No private ZIP naming scheme is required.

| Folder | Required contents |
| --- | --- |
| Firmware | `os0/us/libgpu_es4.suprx.elf`, `os0/us/libgxm_es4.suprx.elf`, `vs0/sys/external/libscemp4.suprx.elf` |
| Base | `eboot.bin.elf`, `sce_sys/param.sfo`, game data and the libc, libfios2 and libult .suprx.elf files in `sce_module` |
| Update | Matching 1.01 `eboot.bin.elf`, patch metadata and updated game files |
| Expansion | Prepared `SILENTHILLBOOKD1/data.dat` |

Setup checks the executable against the regional pack and merges update files into a temporary copy. Your input folders stay unchanged.

Move the whole portable folder together. Keep all installed copies private. Back up **Saves** before updating. Choose the existing destination in the newer installer to rebuild. The launcher keeps settings and saves. Switching region or game revision disables the previous artwork overlay. Reimport the matching full pack before enabling HD again. Check `setup.log` and `Game/session.log` for errors.

## Build from this repository

Developers need CMake and a universal python.org framework installation of Python 3.11 or newer in addition to Apple Command Line Tools. The build packages the arm64 interpreter, standard library and bundled dependencies for players. Run the following from the repository root.

```bash
bash releases/mac/build.sh
```

The script sets up the virtual environment and pinned libraries, runs content and HUD tests, and packages the shared PC interface with Apple file dialogs and SDL Metal. The output ZIP and SHA-256 file are under `releases/out/`. The version comes from the newest stable release notes. Keep all personal inputs outside Git. The default toolchain is `~/BookOfMemories-Private/toolchain-arm64`.

## Bring in a PC update

Save reviewed changes on `codex/macos`. On that clean branch, run the following.

```bash
bash releases/mac/update.sh
```

This fetches and merges the latest main branch from origin, then runs the same build. A conflict stops the build for review. The command never pushes or publishes. Keep the Windows and Linux release workflow unchanged.

Make changes to the installer screens and step order once in `releases/app/app.cpp`. All three platforms use `compile_ui` in `releases/build_app.py`, the pipeline in `pipeline/vitarecomp.py` and the portable layout in `releases/make_portable.py`. Keep prepared-folder validation and app publication in `releases/mac/install.py`. The Mac build script packages and signs the bundle. Rebuild the ZIP after pulling changes.

Before distributing an update, check the ZIP contents, run the four regional builds, test expansion on both 1.01 builds, verify stock and HD launch, controller input, sound, a playable room, and save reload. Check signing and platform requirements on a second Mac.

## Runtime check without game files

This developer check builds the native host with empty guest tables. It requires no game files and produces no player installer. Use a native arm64 terminal, Apple Command Line Tools, Python 3, and CMake. Ninja is optional.

From the repository root, run the following in one shell. Use a dedicated toolchain directory because the setup script replaces its build and library folders.

```bash
export ATIV_MAC_TOOLCHAIN="$HOME/BookOfMemories-Private/toolchain-arm64"
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
bash runtime/platform/macos/setup-toolchain.sh
.venv/bin/python dev/sh-bom/test_centered_hud.py
.venv/bin/python dev/sh-bom/test_hud_editor.py
.venv/bin/python dev/sh-bom/test_content.py
bash dev/sh-bom/test_mac_runtime.sh
```

The check initializes SDL, clears a 16×16 offscreen Metal texture and verifies every RGBA pixel, checks SPIRV-Cross and decoder availability, and starts the arm64 host without arguments. The usage line is expected. No controller is required.
