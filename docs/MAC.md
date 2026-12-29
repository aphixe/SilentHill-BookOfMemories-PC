# Mac setup and maintenance

## Install and play

This experimental installer targets Apple Silicon on macOS 13 or later. Setup requires Apple Command Line Tools and native Python 3.11 or newer at `/usr/local/bin/python3` or `/opt/homebrew/bin/python3`. Allow at least 10 GB free for each build, with extra space for HD artwork. The local app is ad-hoc signed and has no Apple notarization.

1. Extract the installer ZIP into a writable location. Open **Book of Memories.app**.
2. Choose a separate destination for each version you want to keep. Browse to the folder of prepared private ZIPs if Setup has not found it. Keep them intact.
3. Select **US** or **Europe**. Clear **Use update 1.01** to install 1.00. Enable **Expansion Pack** only with the matching 1.01 archive. Scroll to resolution and **Install**.
4. Choose **Play**. Under **Artwork**, import the full v3 texture ZIP for a new installation. An earlier HD installation can use Update Pack 1. Toggle high-resolution textures before launching.

| Region | Base 1.00 | Updated 1.01 | Optional expansion |
| --- | --- | --- | --- |
| US | Mac-US-100-private.zip | Mac-US-101-private.zip | Mac-US-Expansion-101-private.zip |
| Europe | Mac-EU-100-private.zip | Mac-EU-101-private.zip | Mac-EU-Expansion-101-private.zip |

Each prepared archive includes its complete game revision under `fs/app0` and modules under `firmware/vita3k`. Setup validates the executable against the version in the corresponding pack. The Windows reference files stay in the ZIP. Raw Vita backup folders are outside this Mac workflow.

Move the whole portable folder together. Keep all installed copies private. Back up **Saves** before updating. Choose the existing destination in the newer installer to rebuild. The launcher keeps settings and saves. Switching region or game revision disables the previous artwork overlay. Reimport the matching full pack before enabling HD again. Check `setup.log` and `Game/session.log` for errors.

## Build from this repository

Use CMake and the tools listed above. Run the following from the repository root.

```bash
bash releases/mac/build.sh
```

The script sets up the virtual environment and pinned libraries, runs content and HUD tests, and packages the shared PC interface with Apple file dialogs and SDL Metal. The output ZIP and SHA-256 file are under `releases/out/`. The version comes from the newest stable release notes. The private ZIPs stay outside Git. The default toolchain is `~/BookOfMemories-Private/toolchain-arm64`.

## Bring in a PC update

Save reviewed changes on `codex/macos`. On that clean branch, run the following.

```bash
bash releases/mac/update.sh
```

This fetches and merges the latest main branch from origin, then runs the same build. A conflict stops the build for review. The command never pushes or publishes. Keep the Windows and Linux release workflow unchanged.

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
