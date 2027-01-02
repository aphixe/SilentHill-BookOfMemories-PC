# Mac setup and maintenance

## Before opening the installer

**Start in [Project Nativ for Mac](https://github.com/TheLostPantheon/nativ).** Complete setup and decryption of your own firmware and game with your matching license there first. Include any matching update and Expansion Pack you want to use. Then return to Book of Memories Setup.

## Install and play

This experimental installer targets Apple Silicon on macOS 13 or later. Install Apple Command Line Tools if needed. Setup includes its own Python runtime and uses local folders. Allow at least 10 GB free per installation, plus space for optional HD artwork. The app is ad-hoc signed and has no Apple notarization.

1. Extract the installer ZIP and open **Book of Memories.app**. Under **Where to install**, click **Browse** and choose or create a writable folder separate from your input folders. Choose **Copy game files (portable)** to keep an independent copy in that folder, or **Keep game files in Project Nativ** to play from the selected source folders.
2. Setup automatically scans your Project Nativ library when it opens. Keep your prepared firmware, Book of Memories backup, matching license, and any prepared update and Expansion Pack in that library so Setup can find them. Under **Vita firmware**, confirm the selected firmware or click **Browse** to choose a folder containing `os0` and `vs0`.
3. Under **Your game**, review the backup Setup found. Click **Rescan Project Nativ library** after adding prepared files or to choose a region when both are available. The rescan checks firmware and all game inputs again. You can also use **Browse** to select your prepared v1.00 backup and matching `.rif` or `work.bin`.
4. Under **Update and Expansion Pack**, review the matching content Setup found or use **Browse** to select your prepared folders. The expansion requires the matching v1.01 update. Clear both fields to install v1.00.
5. Click **Install**. When setup finishes, choose **Play** or use **Artwork → Import texture ZIP** to select your intact v3 pack. You can change the resolution from the launcher.

### Supported inputs

The Mac build accepts prepared game and firmware folders. Setup checks the base game license's content ID for a match. It uses the license only during setup and leaves the file in its original location.

In `~/Library/Application Support/ProjectNativ/Nativ/library`, Setup looks for the base and update under `decrypted/<title>/app0` and `decrypted/<title>/patch0`. It checks for a matching license alongside `app0`, in the library's `licenses` folder, or under `app0/sce_sys/package`. For the Expansion Pack, it checks for `SILENTHILLBOOKD1` under `decrypted/addcont/<title>`, `decrypted/dlc/<title>`, or the title's `addcont` or `dlc` folder. Use **Browse** for a library or prepared backup stored elsewhere.

| Folder | Required contents |
| --- | --- |
| Firmware | 32-bit ARM ELF modules at `os0/us/libgpu_es4.suprx`, `os0/us/libgxm_es4.suprx` and `vs0/sys/external/libscemp4.suprx`. Setup accepts these names with or without a trailing `.elf`. |
| Base | `eboot.bin.elf`, `sce_sys/param.sfo`, game data and the libc, libfios2 and libult .suprx.elf files in `sce_module` |
| Base game license | Your matching `.rif` or `work.bin` file |
| Update | Matching 1.01 `eboot.bin.elf`, patch metadata and updated game files |
| Expansion | Prepared `SILENTHILLBOOKD1/data.dat` |

Setup checks the executable against the regional pack and layers any update in staging. Linked installations read their game assets and Expansion Pack from the selected source folders. The launcher, compiled game, saves, settings, and any files patched during setup are local to the install. Both storage options leave your input folders unchanged. Command-line setup uses the portable option by default and accepts `--link-library` for a linked install.

### Move saves and update

Under **Saves**, use **Open save folder** to copy saves between Mac and Windows with the game closed. You can also use **Export to zip** on either platform and **Import** on the other. Import accepts a ZIP or a save folder and copies your current saves to **Save Backups** first.

**Run a full rebuild to update to Mac v0.3.51-mac.1.** Quit the game and launcher, back up Saves and replace Book of Memories.app beside Game. Open the new app and choose **Update this install**. Confirm the same region, patch, expansion and storage option as before, then install into that same folder. Keep any linked source folders available. The installer preserves saves and settings. New users can run the same app from the extracted folder and follow the installation steps above.

**Custom fog** starts off. Enter a zone and open **F10 → Display → Tune fog** (Fn+F10 on some keyboards). Enable custom fog to preview changes to density, near mist, noise and film grain while paused. Select **Reset fog settings** to restore the defaults.

**Puzzle controls** — Hold **LB/L1** to aim with either stick. Hold **A/Cross** or a trigger over the piece, drag it to its slot, then release the button before letting go of LB/L1. The cursor stays still for the first 50 milliseconds of an A press to prevent bumps. The front screen uses one contact even when switching sticks. Rear two-point Karma controls still work with **RB/R1**.

On Apple Silicon, **Native** keeps fullscreen output at desktop resolution and adjusts the internal render scale when GPU waits persist. It steps down at most once per cooldown and tries higher quality after 30 stable samples. Choosing a different render scale manually overrides automatic adjustments until the next entry into fullscreen. Set `adaptive_native = 0` in Game/settings.ini to turn scaling off. Metal submissions from the game are paced independently of the window's swapchain. HD sidecar textures load on a worker while the original image remains visible. For comparison, `BOM_ASYNC_HD=0` restores synchronous loading.

Choose your resolution and click **Pre-build shaders & play**. The game window opens for Metal initialization and pauses while it scans the game files. The bar counts known shaders, pipelines and predicted fragment variants together. The game resumes automatically after the queue drains. The first pass can take several minutes. Some variants depend on live gameplay. Unsupported variants are reported separately at completion. The US 1.01 test encountered seven unsupported fragment programs. Use **PLAY** for normal launches. The command-line equivalent from the app bundle is `Contents/MacOS/Book --root "/path/to/install" --prebuild-shaders`.

Switching region or game revision disables the previous HD texture selection. Reimport the matching full pack before enabling HD again.

Move the whole portable folder together. Keep all installed copies private. Check `setup.log` and `Game/session.log` for errors.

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
