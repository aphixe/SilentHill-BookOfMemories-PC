# Book of Memories v0.3.50 for Windows, Linux and macOS

[Windows setup](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/download/v0.3.50/SilentHillBoM-PC-Setup-v0.3.50.exe) · [Linux AppImage](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/download/v0.3.50/SilentHillBoM-v0.3.50-x86_64.AppImage) · [Linux standalone](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/download/v0.3.50/SilentHillBoM-Linux-Setup-v0.3.50) · [Mac setup (Apple Silicon, experimental)](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/download/v0.3.50/Book-of-Memories-Mac-Setup-v0.3.50-mac.1.zip)

## Experimental camera and lock-on (#20)

Press **F3** during gameplay to switch between the original view and third person. Open **F10 → Controls → Experimental camera and targeting** to adjust the camera. Enable **Over the shoulder** for a right-shoulder view. Camera distance defaults to 9.0 and ranges from 5.5 to 14.0. **Fade blocking walls** helps reveal the player while keeping the floor visible. Some scenery may still obscure the view or look grainy.

Enable **Enemy lock and ring** to use **R3**, **Tab** or **middle-click** in either view. The first tap selects the nearest eligible enemy. Tap again to cycle, or hold for 0.4 seconds to release. A gold ring marks the target. Move sideways to strafe around it. **Ctrl+Tab** keeps the original Tab binding.

Turn on **Follow locked enemy** to turn the third-person camera toward your target. You can still pan with the mouse or right stick. Use the standard touch controller layout for these shortcuts. Camera and targeting features are optional and experimental.

## Cabinet display fix (#16)

Opening a cabinet on a 16:10 display could squeeze the entire room into 16:9. The background now stays full height while browsing items. For the centered interface, choose **F10 → Display → Aspect ratio → 16:10**, **Picture fit → Fit** and **HUD proportions → 16:9 centered**.

## Installing this update

Back up your Saves folder and close the game first. Use your own game and firmware files, including the same game update and DLC as before.

- **Windows** — Download SilentHillBoM-PC-Setup-v0.3.50.exe. Run it beside your existing Game and Saves folders, choose **Update this install** and rebuild.
- **Linux and Steam Deck** — Choose the AppImage or standalone Linux setup, mark it executable and select your existing installation. **Use full setup for this release.** The new targeting hooks require regenerating game code, so a v0.3.49 Quick update cache is incompatible.
- **Mac (experimental v0.3.50-mac.1)** — Extract the ZIP and open **Book of Memories.app**. Requires Apple Silicon, macOS 13 or later and Apple Command Line Tools. The app is ad-hoc signed and has no Apple notarization. For an existing installation, replace the app beside Game, choose **Update this install** and run a full rebuild with the same storage options. [Mac setup guide](https://github.com/aphixe/SilentHill-BookOfMemories-PC/blob/codex/macos/docs/MAC.md)

VR builds remain separate.
