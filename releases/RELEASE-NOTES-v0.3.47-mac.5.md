## Apple silicon Mac update

This experimental build focuses on keeping FPS steadier during longer sessions and making puzzle pieces easier to pick up and drag.

- **Native fullscreen** keeps your display at desktop resolution. When the GPU falls behind, the game reduces internal resolution, then tries a higher setting again after sustained smooth play. Metal also limits how much rendering work can queue up.
- **HD textures** load in the background. You may briefly see the original artwork while the HD version loads.
- **Pre-build shaders & play** shows progress and how many items remain. Gameplay waits for the known and predicted shader queue to finish. Some effects still compile during play. The launcher reports unsupported variants separately. Use **PLAY** for regular launches.
- **Puzzle controls** now keep one front cursor when switching sticks. Holding A takes priority over backpack shortcuts, and a brief pause at pickup plus a wider stick deadzone help prevent upward drift. Rear two-point Karma controls remain available.

### Drag a puzzle piece

Hold **LB/L1** and aim with either stick. Hold **A/Cross** or a trigger, move the piece, then release A or the trigger to drop it before releasing LB/L1.

### Install or update

Download **Book-of-Memories-Mac-Setup-v0.3.47-mac.5.zip** below and unzip it. The same app handles both paths.

- **Existing players** — Quit the game and launcher. Back up `Saves`. Replace only `Book of Memories.app` beside `Game`, open it and click **Update this install**. Rebuild once in the same folder with the same region, patch, DLC and storage choices. Keep linked files available. Setup preserves saves and settings.
- **New players** — Follow the [Mac guide](https://github.com/aphixe/SilentHill-BookOfMemories-PC/blob/v0.3.47-mac.5/docs/MAC.md). You need Apple silicon, macOS 13 or later, Apple Command Line Tools, 10 GB free and your own prepared game files. The app is ad-hoc signed and has no Apple notarization.

Tested on a 5K display with HD textures and an Xbox Series X controller. Performance varies by Mac and scene. Full playthrough reports are welcome. If you see a slowdown or a missed drag, [report it here](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/new) with your Mac chip, macOS version, display resolution, HD setting, controller and the room where it happened. Please leave game files, licenses and keys out of reports.
