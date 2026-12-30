# Book of Memories v0.3.48 for Windows and Linux

Open the launcher and choose **Pre-build shaders & play**. The game scans your installed files, shows progress while it prepares known and predicted shaders and Vulkan pipelines, then continues automatically. The first run can take several minutes. The number of jobs depends on the game files, graphics settings and previously recorded effects.

Use **PLAY** for regular launches. You can run preparation again after a GPU or driver change. Some effects still compile during play. Unsupported builds are counted separately and logged in Game/session.log. A skipped shader can also cause a skipped pipeline.

### Choose one download

- **Windows x64** — Run `SilentHillBoM-PC-Setup-v0.3.48.exe`. Open the installed launcher to see the shader button.
- **Linux and Steam Deck** — Choose `SilentHillBoM-v0.3.48-x86_64.AppImage` or `SilentHillBoM-Linux-Setup-v0.3.48`. Both contain the same installer. Enable **Is executable** in file permissions, then open the file. The AppImage reopens the default installation in `~/.local/share/Silent Hill Book of Memories`. For a custom location, use the launcher in that folder.

Supply your own game and firmware files. The optional `.sha256` files let you verify each download. This release adds 105 shader recipes and 81 pipeline recipes recorded with the European edition.

- **Steam launch options** — Use `--prebuild-shaders` for a preparation run. Switch back to `--play` afterward.

Existing installations need the updated game runtime as well as the launcher. Back up saves before updating and reselect the installed update and DLC during setup. Keep the shader cache local to each machine.

### Testing and known limitations

The RTX 4080 Windows test processed 6,850 jobs. The WSL2 European v1.01 test with the Expansion Pack processed 6,772 jobs and built 105 additional European shaders. Each test skipped seven unsupported predicted shaders and their seven dependent pipelines.

In an extended headless WSL2 test, llvmpipe crashed at 2× render scale. The 1× retry reached Zone 1 and completed 7,800 frames. Hardware Vulkan on Linux and Steam Deck remain untested.
