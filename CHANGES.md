# Project Nativ v0.1.6

The runtime, recompiler, pipeline and launcher sources follow [v0.1.6](https://github.com/TheLostPantheon/nativ/tree/1707e5053045694b11986464cfa5819efdcf0e70).
This update uses upstream's shader translator, raw render targets, keyboard dialog and shared file path handling.
The port keeps its separate save folder, load timing, controls, menu gamma safeguard and encounter fixes.

- Keep the game's internal register stepping in the CPU and GPU shader paths so the menu and scenery stay lit.
- Use the recompiler's memory-backed registers for functions with at least 10,000 instructions to reduce compile time.
- Avoid replacing an identical SDL DLL when another Windows test build is running.
- Issue #10. Skip a draw when either bound program has no shader data, before queuing GPU work.
- Issue #11. Record thread waits and renderer lock timings in slow portable sessions.

## History before the update

This repository's first commit is the unmodified source of the Project Nativ v0.1.5 Windows release. For the original port, `git diff` from that commit shows every change. Started November 2026.

## Added

- `packs/PCSE00011/`: the game pack for Silent Hill: Book of Memories (US, 1.00), with its code hooks
- `releases/`: the setup and launcher program, default controls and the release builder
- `third_party/imgui/backends/`: Dear ImGui's Windows, Direct3D 11 and SDL renderer backends, unmodified, for that program
- `dev/sh-bom/`: shader sources and the replay build script used for this port
- `.gitignore`, `.gitattributes`, this file, and a new `README.md`. Project Nativ's is kept as `docs/NATIV-README.md`.

## Recompiler (`recompiler/recomp.py`)

- Tail calls no longer overwrite the link register
- Added the NEON `vzip` and `vuzp` instructions

## Shaders (`runtime/gfx/usse.c`, `usse_internal.h`, `usse_spirv.c`)

- Corrected the repeat rule for internal registers, which fixed black scenes and lighting
- Corrected the VBW repeat count, and added subroutine calls and returns, which fixed invisible UI
- Added the SOP2, SOP2M and SOP3 instructions, dispatch-loop branches and texture-buffer sampling

## Graphics (`runtime/gfx/gfx_gpu.c`, `vk_shaders.h`, `display.c`)

- A G-buffer stored as F16F16F16F16 and read as U8U8U8U8 is now read at the render scale. Gameplay lighting used to read it at
  the Vita's resolution, which left the 3D blocky at high resolutions.
- Added `sceDisplayGetVcount`
- Added debug switches, which do nothing unless their `RECOMP_*` environment variables are set

## Window and input (`runtime/ui/window.c`, `overlay.cpp`)

- Mouse buttons can be bound to Vita buttons, and menus work with the arrow keys, Enter and Esc
- Alt+Enter fullscreen at the display's resolution
- Volume keys, with the level saved

## Kernel and files (`runtime/core/kernel.c`, `main.c`, `io.c`)

- Added missing thread functions (current priority, exit thread)
- Added `RECOMP_SAVEDATA`, which keeps saves in a folder of their own, and `RECOMP_PLAIN_TITLE` for the window title
- Added `RECOMP_IO_OPEN_DELAY_MS`, because the game's loading code expects slower storage than a PC's
- Added debug logging for aborts and hangs
