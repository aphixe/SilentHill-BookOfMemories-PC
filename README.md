# Silent Hill: Book of Memories for PC

An unofficial native port for Windows, Linux, Steam Deck and Apple silicon Macs, built with [Project Nativ](https://github.com/TheLostPantheon/nativ). Setup compiles the game locally from your own copy. No game files, firmware or licenses are included.

[Windows download](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.51) · [Linux downloads](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.50) · [Mac prerelease](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.47-mac.5) · [HD textures](#hd-textures) · [Controls](#controls) · [Saves](#saves) · [Release history](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases)

## What experimental and test builds mean

We've seen these builds run. We're asking players to look for major bugs, crashes, and anything that blocks progress during longer sessions. One Windows player has reported completing the full game. We're still looking for full playthrough reports on macOS. We'll use reports to reproduce issues and update the affected builds and setup instructions as fixes are ready. [Report a bug or crash](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/new) · [Windows playthrough report](#player-report-and-tips-for-zone-18)

## Apple silicon Mac

[![Apple silicon Mac experimental build out now](assets/mac-experimental.png)](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.47-mac.5)

**Mac Build 5** improves frame pacing in Native mode, loads HD textures in the background and adds **Pre-build shaders & play**. For puzzles, hold **LB/L1**, aim with either stick, hold **A/Cross** to drag and release it to drop. Switching sticks keeps one front cursor.

**Already installed?** Back up your saves, replace the app beside `Game`, then choose **Update this install** for a one-time rebuild. Keep the same region, patch, DLC and storage options. [Mac update guide](docs/MAC.md)

**Use [Project Nativ for Mac](https://github.com/TheLostPantheon/nativ) first.** Complete setup and decryption there for your own firmware, game and any matching update or DLC. Have your matching base game license ready. Our installer reads the prepared files.

1. [Download the experimental Mac build](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.47-mac.5), extract the ZIP and open **Book of Memories.app**. You need macOS 13 or later, Apple Command Line Tools and at least 10 GB free. The app is ad-hoc signed and has no Apple notarization.
2. Check the automatic scan. Use **Rescan Project Nativ library** or **Browse** for missing folders. Choose US or Europe, v1.00 or v1.01. The Expansion Pack requires the matching v1.01 update.
3. Choose a separate test folder and click **Install**. **Copy game files (portable)** keeps an independent copy. **Keep game files in Project Nativ** saves space and requires the source files to stay in place.

Back up saves before updating. Please report crashes or progression blockers on Mac, especially when testing the Expansion Pack. [Read the Mac guide](docs/MAC.md) or [report an issue](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/new) with your chip, macOS version, region, patch, DLC, storage choice and steps to reproduce. Never attach game files, firmware, keys or licenses.

## HD textures

![Book of Memories HD](assets/book-of-memories-hd.png)

### Optional HD pack v3

The same pack works with **US and European versions 1.00 and 1.01**, with or without DLC installed. Playing the expansion requires the **1.01 update for your region**.

- **New installation** — [Full HD v3 ZIP (4.50 GB)](https://drive.google.com/file/d/1wR-VYGb5KDVeU9MXKT8hyoW8MmasvIbW/view?usp=sharing) includes all texture updates.
- **Earlier HD pack installed** — [Texture Update Pack 1 (23.4 MB)](https://drive.google.com/file/d/12aN_K0zroBCRJzBc0-QFr0jzjO_5VxFx/view?usp=sharing) adds the latest shop and shopkeeper textures. Skip this if you installed the full v3 ZIP.

Back up **Saves** before updating an existing installation. Run the latest Setup for your platform. Import your chosen ZIP intact under **Artwork** in the launcher. To use original artwork, skip the download or turn off **High-resolution textures**.

## Features

![HD textures, Apple silicon, Steam Deck, backpack shortcuts, custom controls, 4K and 16:10, CRT and cartoon shaders, third-person view, save backups, experimental Windows VR, experimental multiplayer and HUD editor](assets/features.png)

| Area | Highlights |
| --- | --- |
| [Backpack shortcuts](#backpack-shortcuts) | Press **9** to open the bag, use **1–8** for visible slots or scroll through weapons. Hold **LB** and use the D-pad for health, ammo and repairs. |
| [Controls](#controls) | Remap keyboard and controller inputs in **F10**. Use quick heal, [Karma and puzzle controls](#karma-and-puzzles) without a touchscreen or rear touchpad. |
| [Display](#startup-resolution) | 4K rendering, 16:9 and 16:10, centered menus, [CRT and cartoon effects](#display-effects) and an [experimental HUD editor](#experimental-hud-editor). |
| [Game options](#music-and-optional-cheats) | Music volume, optional rewards, zone travel and cheats. Back up saves before changing attributes. |
| [Portable installs](#the-portable-folder) | US and European editions, optional update and expansion, [language options](#game-language) and [save transfers](#saves). |
| [Experimental Windows VR](#windows-vr-preview) | Separate preview for US v1.01 on Windows. Play on a floating stereo screen with adjustable depth and grip controls. Tested on Quest 3 with Virtual Desktop. |
| Other previews | [Third-person camera](#experimental-third-person-camera) and [multiplayer](#experimental-multiplayer). Platform testing varies. |

[Windows install](#install) · [Linux and Steam Deck](#install-on-a-steam-deck) · [European edition](#installing-the-european-edition) · [Zone 7 testing](docs/Butcher.md) · [Zone 18 tips](#player-report-and-tips-for-zone-18) · [Build from source](#building-from-source)

## Status

The game has reached gameplay with sound, saves, controller support, and keyboard and mouse controls. One Windows player reported finishing the game and shared the issues they encountered along the way. Keep a copy of your saves while testing.

**Linux testing (Ubuntu under WSL 2)** — The [v0.3.24 Linux installer](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.24) successfully installed the European v1.01 update and Expansion Pack DLC (PCSB00115). The game opened the DLC data, loaded a copied save and reached Zone 1. The test ran for 7,800 frames without crashing.

WSL used llvmpipe for software Vulkan rendering. Hardware-accelerated Linux performance and Steam Deck gameplay remain unverified.

| Works | Details |
|---|---|
| Graphics | Deferred lighting, UI and depth, drawn on your GPU with Vulkan |
| Resolution | Gameplay 3D renders at full 4K, not stretched from the Vita's resolution |
| Fullscreen | Alt+Enter uses your display's resolution and keeps the game's aspect ratio |
| Controls | Keyboard and mouse, and controllers |

Known problems:

- Very bright surfaces, like faces under strong light, can show small teal flecks.
- Small dark patches may appear in some blood decals and shadows.
- Multiplayer is experimental. Four local Windows sessions entered Zone 1 together. Play between separate PCs, Linux multiplayer and Steam Deck multiplayer still need testing.
- Long play sessions have had little testing.

### Player report and tips for Zone 18

[Sephira1987 finished the game](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10#issuecomment-7920689634) and shared these tips after [further crashes involving Butcher and Schism in Zone 18](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10#issuecomment-7913768329). Crashes can still happen.

- Avoid slow traps. If an enemy gets caught, wait until it leaves the trap before finishing it off.
- Defeat Butcher variants quickly.
- Defeat Schism variants quickly.
- Once you find a save point, return to it every three or four rooms to limit lost progress.

## Update 1.01 and DLC support

> The following setup instructions through **Install** cover Windows and Linux. Mac users should follow the [Mac guide](docs/MAC.md).

Start with the v1.00 base game. Use the same title ID for all folders. The US edition uses `PCSE00011` and Europe uses `PCSB00115`.

| To play | Update v1.01 | Expansion Pack |
|---|---|---|
| Original v1.00 | Leave blank | Leave blank |
| Updated v1.01 | Choose `patch/<title ID>` | Leave blank |
| v1.01 with the Expansion Pack | Choose `patch/<title ID>` | Choose `addcont/<title ID>/SILENTHILLBOOKD1` |

The Expansion Pack requires v1.01. Setup recognizes an already extracted European DLC folder by its metadata and data checksum. For a backup requiring a license, use the matching DLC license under **DLC license** if automatic detection fails. Keep the update separate from the original game folder. When rebuilding, select the optional content you want to keep. Back up saves before changing versions. Use a separate install folder to keep your original game and saves intact.

For command-line setup, add `--patch <folder>` and optionally `--dlc <folder>` and `--dlc-license <file>` to the regular install command. Setup rejects a DLC selection without the patch.

Follow [issue #5](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/5) for testing updates. Contributions with testing notes are welcome. Please leave game files, DLC files and licenses out of issues and pull requests.

## What you need

- 64-bit Windows 10 or 11, or 64-bit Linux such as SteamOS, and a GPU with Vulkan drivers
- About 5 GB of free disk space during setup for the base game or 8 GB with the update
- **Your copy of the game** in a folder with `eboot.bin` and `sce_sys/param.sfo`. Setup verifies the executable against the [US](packs/PCSE00011/pack.toml) or [European](packs/PCSB00115/pack.toml) pack.
- **Sony's Vita firmware**, either of:
  - the firmware update file (`PSP2UPDAT.PUP` or `PSVUPDAT.PUP`) from Sony's PS Vita system software update page
  - a [Vita3K](https://github.com/Vita3K/Vita3K) folder with the firmware installed

## Installing the European edition

1. Use a Setup build that lists Europe (`PCSB00115`) under **Your game**. Choose a separate install folder to keep US saves and settings separate.
2. Select your Vita firmware file or the Vita3K folder containing `os0` and `vs0`.
3. Under **Your game**, select your extracted `ux0/app/PCSB00115` base folder or an existing Project Nativ `dump/decrypted/PCSB00115/app0` folder. Confirm **Europe PCSB00115 v1.00**. A package file, update or DLC folder cannot serve as the base game.
4. You do not need Project Nativ or a separate ELF. For Vita3K, keep the matching license under `ux0/license/app/PCSB00115` or select your own .rif or work.bin under **Base game license**. Never post license files in an issue.
5. For v1.01, choose `ux0/patch/PCSB00115` under **Europe update v1.01**. For the original game, leave both optional folders empty.
6. For the Expansion Pack, also select `ux0/addcont/PCSB00115/SILENTHILLBOOKD1`. Leave the DLC license field blank for an already extracted, verified copy.
7. Confirm the version and DLC selection, click **Install**, wait for compilation to finish, then click **PLAY**.

## Install

1. Download `SilentHillBoM-PC-Setup-<version>.exe` from the Releases page. It holds everything setup needs, so nothing else
   is downloaded.
2. Run it. Windows may warn you, because the program isn't signed.
3. Choose an install folder, your firmware, your base game folder and any [optional content](#update-101-and-dlc-support), then press **Install**. The build takes about 8 minutes on
   a modern PC and uses all its CPU cores.
4. Press **PLAY**.

When setup finishes, you can delete the download. Setup builds the game on your PC from your own files, then removes the
tools, the firmware and everything else it no longer needs.

## Windows VR preview

**[Download Windows VR Setup v0.3.50-vr.1](https://media.githubusercontent.com/media/aphixe/SilentHill-BookOfMemories-PC/480d69c3b27d8b800a3f25fccf046cf0378f9b9b/downloads/SilentHillBoM-PC-Setup-v0.3.50-vr.1.exe)** (184 MiB) · [SHA-256 checksum](https://raw.githubusercontent.com/aphixe/SilentHill-BookOfMemories-PC/480d69c3b27d8b800a3f25fccf046cf0378f9b9b/downloads/SilentHillBoM-PC-Setup-v0.3.50-vr.1.exe.sha256)

This experimental preview requires Windows and the US edition updated to v1.01 (`PCSE00011`). Back up your saves before updating. The floating stereo screen, grip controls, depth settings, touch cursor and F10 menu have been tested on Quest 3 with Virtual Desktop. The new camera and targeting features have been tested with simulated headset input. Feedback on comfort and ring alignment is welcome.

- **Camera** — Press **F3** to switch between the default overhead view and third person. Head tracking works in both views. Open **F10 → Controls → Experimental camera and targeting** to adjust camera distance, switch to **Over the shoulder** or enable **Fade blocking walls**.
- **Targeting** — Enable **Enemy lock and ring** with the standard touch layout. Tap **R3**, **Tab** or **middle-click** to lock onto the nearest eligible enemy. Tap again to cycle or hold for 0.4 seconds to release. Move sideways to strafe around the marked enemy. A closer enemy won't take the lock.
- **Camera follow** — Enable **Follow locked enemy** to turn the third-person camera toward your target. Pan with the right stick or mouse to override it temporarily. Leave this off if automatic turns feel uncomfortable.

This build also fixes the 16:10 picture squeeze when searching cabinets and keeps the journal aligned with the centered HUD.

### Quest 3 with Virtual Desktop

1. Run the preview Setup with your own game files and, for the expansion, the matching regional 1.01 update.
2. Run Virtual Desktop Streamer on your PC. Open Virtual Desktop on the Quest 3 and connect to the PC on the same network. [Virtual Desktop setup and downloads](https://www.vrdesktop.net/)
3. In the Book of Memories launcher, tick **Play in VR**, choose **Virtual Desktop (VDXR)**, and click **PLAY**. For a trial run, click **Test VR with a copied save** instead.

### Try SteamVR with a copied save

1. Install SteamVR through Steam. If you use Virtual Desktop on Quest, stay connected and start SteamVR from the headset’s Virtual Desktop menu. Wait for SteamVR to recognize your headset.
2. In the Book of Memories launcher, tick **Play in VR**, choose **SteamVR**, and click **Test VR with a copied save**. The test runs muted and writes progress to a separate copy of your save.
3. Hold either grip to move the floating screen. Press **F10** for game settings or **~** for VR depth and eye separation. Hold **LB** on a mapped gamepad to show the front-touch cursor.

SteamVR should work with compatible headsets. Reports from other Quest models and PC VR headsets are welcome. Include your headset, runtime, GPU, and what happened. [Share your results in the VR testing feedback issue](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/18)

## Startup resolution

**Match native display** is on by default. The game starts fullscreen at the display's current resolution. Turn it off to enable **Custom resolution** and choose a windowed preset, including **1280×800**, **1920×1200**, and **2560×1600**.

The choice is saved per installation. Set it in Setup or the installed launcher under **Game resolution**, or change it in the game under **F10 → Display → Output resolution** or **View → Resolution**.

In **F10 → Display**, **Aspect ratio → Auto** opens up the camera vertically at 16:10. Choose **16:10** to force that framing, **16:9** for exact widescreen or **Original** for the original camera. Use **Render scale** to adjust how finely the game draws the scene.

Gameplay fills the taller screen. The minimap, health bars and inventory now share one centered 16:9 area. On a 1280×800 display the HUD uses the middle 1280×720, leaving 40 pixels of gameplay above and below. Standalone game menus use that same area with black bars. F10 keeps its independent layout.

Under **F10 → Display**, leave **Aspect ratio** on **Auto** and **Picture fit** on **Fit**. **HUD proportions → 16:9 centered** is the new default. If you previously saved a preference, select it explicitly. **Edges** restores the previous edge alignment and **Stretched** fills the taller picture. The F10 menu scales with the window and is about 2.5 times larger at 4K.

To add these controls to an existing installation, put the new Setup in your install folder beside **Game** and **Saves**. Open Setup, choose **Update this install**, and rebuild in the same folder using your game files and any update or DLC you already use. Setup preserves the saves and settings in that folder.

## Prepare shaders on Windows and Linux

Choose **Pre-build shaders & play** in the launcher to prepare Vulkan shaders and pipelines before play. The game starts automatically when the queue finishes. Use **PLAY** for regular launches. In Steam, use `--prebuild-shaders` for one launch, then restore `--play`.

## Install on a Steam Deck

**Updating to v0.3.50 requires full setup** because the targeting hooks change the generated game code.

[Linux Quick update instructions](releases/RELEASE-NOTES-v0.3.49.md) · Builds made before v0.3.49 need one full setup to enable incremental updates.

1. Switch to Desktop Mode, and copy your firmware file and game folder onto the Deck.
2. Download either the x86-64 AppImage or `SilentHillBoM-Linux-Setup-<version>` from the [latest release](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/latest). Both contain the same installer.
3. Right-click the file, open **Properties > Permissions**, and turn on **Is executable**.
4. Run it, choose your folders and press **Install**. Keep the Deck plugged in, because the build uses all its CPU cores.
5. Press **Add to Steam** in the launcher. You can then start the game from your library in Gaming Mode, where the launcher
   works with the Deck's controls.

The AppImage reopens the default installation in `~/.local/share/Silent Hill Book of Memories`. For a custom location, open the launcher in that folder. Both installers work on other x86-64 Linux systems. File pickers need `kdialog` or `zenity`, and otherwise you can type the
paths. Saves work on both systems, so one Syncthing folder can keep a Windows PC and a Deck in step.

## The portable folder

```text
Silent Hill Book of Memories/
    Silent Hill Book of Memories        launcher (.exe on Windows)
    Game/                               the game and its settings
    Saves/                              your saves, and nothing else
    Save Backups/                       what an import replaced
```

The folder is about 1.6 GB, and all its paths are relative. Move it, rename it or copy it to another PC with the same operating
system, and it keeps working. On Linux, `--play` skips the launcher and goes straight into the game.
A desktop shortcut is optional, and the launcher updates it after a move.

### Saves

- **Syncing:** point [Syncthing](https://syncthing.net) or a similar tool at the `Saves` folder. Close the game and let the
  sync finish before you play on another machine. Settings stay in `Game`, so each machine keeps its own.
- **Export** writes your saves to a zip file.
- **Import** takes a zip file or a folder. Your current saves are copied to `Save Backups` first.

To update, run a newer setup program and choose the same folder. You will need your firmware and game files again. Your saves
and settings are kept.

## Experimental multiplayer

Two to four people can play through the game’s **Ad Hoc Game** menu. One player hosts. You don’t need to rent a server or forward router ports. Each player needs a separate copy of the port built from their own game files. For solo play, use **PLAY** as usual.

### Choose a network

Everyone should back up their **Saves** folder and rebuild with the [v0.3.30 installer](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.30). Use matching game versions and installed content. The four-player test used US v1.01 with the Expansion Pack.

- **Host on LAN** is the default. Use a trusted home Wi-Fi or Ethernet network with all players on the same private IPv4 subnet. No Tailscale account, internet connection or IP entry is needed for this mode. LAN traffic is unencrypted. Avoid public Wi-Fi and guest networks that isolate devices.
- **Host on Tailscale** is for players who can reach each other over Tailscale. All players need Tailscale running for this mode.
- **Join game** detects the network from the invite code, regardless of the host selection on the guest’s launcher.

### Optional Tailscale setup
1. Each player should [install Tailscale](https://tailscale.com/download) and sign in with their own account. Tailscale offers a [free Personal plan](https://tailscale.com/pricing).
2. Use a private Tailscale network (tailnet) for trusted players. If friends aren’t members yet, the network admin can [invite each player](https://tailscale.com/docs/features/sharing/how-to/invite-any-user) from the **Users** page. Only invite people you trust with the access your network grants. Each player must accept their own Tailscale invitation and connect their gaming PC to that network.
3. Check that everyone can reach everyone else. The guests exchange game traffic directly with each other as well as the host. A game code alone doesn’t grant network access.

### Host a game

1. Open the launcher and expand **Multiplayer / LAN or Tailscale (experimental)**. On Linux, open the launcher without `--play`.
2. Choose **Host on LAN** or **Host on Tailscale**. Set **Players including you** to the exact group size (2–4). Click **Host game**, then **Copy invite**. Send the same 27-character code privately to each guest. Keep the launcher open.
3. When all seats fill, the game launches automatically. Choose **Multiplayer → Ad Hoc Game → Host Ad Hoc Game** and select a zone. Start with Zone 1 for testing.
4. Wait until everyone sees the full roster, then press the on-screen **Start** button.

### Join a game

1. Expand **Multiplayer / LAN or Tailscale (experimental)**, paste the host’s code into **Paste invite code**, and click **Join game**. You don’t need anyone’s IP address.
2. Once everyone connects and the game opens, choose **Multiplayer → Ad Hoc Game → Join Ad Hoc Game**. Select the host’s room and confirm. The host must select a zone before the room appears.

### If a connection fails

- If the player count is wrong or someone drops out, use **Cancel room** and create a fresh invite. The launcher waits up to three minutes. Late joins, reconnects and host migration are unsupported.
- Check that everyone is on the same private subnet for LAN or connected to the same tailnet for Tailscale. Allow TCP 43759 on the host and UDP 43760–43763 between players on the chosen network. Keep codes private. They contain the host address and room token. Players exchange network addresses.
- Four muted, headless Windows sessions on one PC reached Zone 1 and synchronized movement. Separate PCs and longer sessions still need testing. If something fails, save **Game/session.log** before restarting. Please report the player count, operating systems, game versions, zone and where the connection stopped. Review logs for private details before posting. Never post your invite code.

## Experimental third-person camera

Select **Third-person camera** before pressing **PLAY**, or press **F3** during gameplay to switch between the original view and a closer view that follows your character. The original view is the default.

Scroll down to **F10 → Controls → Experimental camera and targeting**. Switch on **Third-person camera** here or press **F3**. This switch lasts for the session. The other options save automatically.

- **Camera distance** adjusts both third-person views from 5.5 to 14.0. Select **Reset** to return to 9.0.
- **Over the shoulder** moves the camera to the right. Leave this off for the original centered third-person view.
- **Follow locked enemy** turns either third-person view toward your current target. Pan manually to interrupt tracking. The vertical angle stays under your control.
- **Enemy lock and ring (R3 / Tab / middle-click)** lets you click the right stick, press **Tab** or click the **middle mouse button** to lock onto the nearest eligible enemy in overhead or third person. During gameplay, **Ctrl+Tab** keeps the original Tab binding. In menus, Tab works as usual. A gold ring marks your target. Move the left stick sideways to strafe around it while facing it, or forward and back to close or open the distance. A closer enemy won't steal the lock. Tap any of the three controls to cycle through eligible enemies. Hold one for 0.4 seconds to release. Use **Home** to reset the camera and the rear touch modifier plus **R3** to lock the rear cursor. This shortcut uses the touch controller layout. The game's regular hold-to-target control still works.
- **Fade blocking walls** fades nearby room surfaces around the center of the picture in either view. Some scenery may still block the camera or look grainy.

- Under **F10 → Controls**, enable **Invert right stick Y** to reverse vertical camera movement. Mouse, keyboard and touch cursor movement keep their own directions.
- Enable **L3 / R3 camera controls** in the same menu to switch cameras with **L3** and reset the third-person view with **R3** when R3 targeting is off. Both settings save automatically and default to off.
- With camera clicks enabled, hold **LB + L3** to lock the front cursor or **RB + R3** for the rear cursor, then release the bumper. Click either stick to exit the cursor before using camera shortcuts. If you swapped the shoulder controls, use the corresponding touch trigger instead.
- Open **F10 → Controls → Right stick sensitivity** to adjust third-person camera speed from **0.10× to 5.00×**. The default is **1.00×**. This saves automatically and leaves mouse, keyboard and touch cursor speed unchanged. The quick Controls menu has the same slider.
- On Windows, the game polls the active controller every frame. We tested a real Xbox Series X controller over Bluetooth through XInput in headless gameplay. At full right deflection, setting 0.50× halved the default rotation speed and 2.00× doubled it.
- Look around with the mouse, right stick or **I/J/K/L**. Press **Home** to face the direction your character is facing. In third person the right stick rotates the camera independently of character facing. Keyboard controls also check physical key positions.
- Hold **Alt** to use the mouse pointer. While the front or rear touch cursor is active, the right stick moves the cursor.
- The rooms were designed for an overhead camera. Walls can block the view and scenery may end abruptly. Switch back with **F3** for puzzles or tight spaces.

## Game language

1. Back up **Saves**, then rebuild with the [v0.3.30 installer](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.30) and your game backup. Reselect any update and DLC you use.
2. Start the game, press **F10** and open **Game → Language**. Choose **French**, **Spanish**, **Portuguese (Brazil)**, **German**, **Italian** or **Japanese**.
3. Quit and relaunch the game to apply the saved choice. Choose **Automatic (English)** and restart to switch back.

**Japanese** needs a font with Japanese characters. On Windows, the game detects Noto Sans JP if installed as NotoSansJP-VF.ttf in Windows Fonts. On either platform, you can put a Noto Sans JP TrueType font in the Game folder as **NotoSansJP-Regular.ttf**. Restart the game for the option to appear.

These options use the translations in your game backup. Some prompts may remain in English. Voice language follows the game’s own selection. The launcher and F10 menu stay in English.

### European compatibility check

For normal play, follow the [European installation instructions](#installing-the-european-edition). If Setup rejects your copy, this optional offline checker can help identify a different build.

1. Open the [checker on GitHub](https://github.com/aphixe/SilentHill-BookOfMemories-PC/blob/main/tools/BookOfMemories-RegionCheck.html) and click **Download raw file** (down arrow). Open the saved HTML file in Chrome or Edge on your computer.
2. Choose the **PCSB00115** folder from your Vita3K installation containing **eboot.bin**, **language.pod** and **sce_sys**. The browser may label this step “Upload”. The checker runs locally and sends nothing over the network.
3. The checker automatically reports the installed program layout, language tables and sound banks. **Save report (.txt)** is enough for this step. No PowerShell or separate ELF is required. A raw backup may lack readable headers. Matching headers alone cannot confirm compatibility.
4. If you already have a readable **eboot.bin.elf** for the same edition and version, the checker detects it in the folder. If stored separately, use **Optional** to select it. This adds a program fingerprint, memory layout and comparisons at the locations used by the US port. Skip this step if you only have a raw backup.
5. Click **Save report (.txt)** or **Copy summary**. Review the text before sharing it in [issue #14](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/14). Check the update folder separately. Keep game files, licenses and saves private.

## Music and optional cheats

Press **F10 → Game** to adjust **Music volume** separately from master volume. The quick Game menu has the same slider. The setting persists between launches.

**No Keys Required** is a separate single-player cheat. Normal locks remain the default. Open the installed launcher, expand **Cheats**, and check **No Keys Required** before starting the game. Interact with the padlock normally. This skips the key requirement and cost for this launch only. It does not give you inventory keys or skip other objectives. Back up **Saves** first because opened doors may stay open in your save.

Open the installed launcher directly and expand **Cheats** before pressing **PLAY**. Select **God mode**, **Infinite weapon durability**, **Unlimited ammo**, **Unlock Zones 1-100**, **Modify attributes**, or **Lock karma** independently. God mode lets you take damage and react to hits, but keeps you at 1 HP when a hit would kill you. You can still heal normally. Karma can stay at its starting value or at a level you set from 0 to 100 (50 is neutral). Unlimited ammo keeps a loaded weapon from spending rounds. Load an empty gun first. Durability prevents wear on equipped weapons without repairing damage or adding ammunition.

**Shop and reward cheats** work independently or together. Each switch resets after launch. **Back up Saves first.** The game can autosave your balance, items and upgrades. Switching a cheat off does not restore your previous save.

- **Instant reward unlocks** gives the highest backpack tier, unlocks seven power attacks, and grants one of each missing artifact from your installed content. It preserves existing copies and equipped gear. It includes the early reward options below, so shop accessories are available and eligible weapons can appear from Zone 1. Weapons still need to be picked up or bought. The cheat does not mark missions complete.
- **Unlimited money** refills Memory Residue (MR) to 999,999 when the balance drops below that amount. Normal prices still appear unless you also enable free purchases.
- **Free shop purchases** sets buy prices to zero. Choose items and confirm checkout as usual. Sell prices, inventory limits and stock restrictions still apply.

**Early rewards** are separate, off by default, and reset after launch. **Early weapons** and **Early artifacts** lower the first eligible zone for drops and shop stock. **Early backpacks and power attacks** makes upgrades eligible for sale from Zone 1. Prices, stock rotation, random drops and other prerequisites still apply. **Unlock character accessories** makes shop hats and face accessories available by default. The installed character classes already start available. DLC content still requires the DLC. Back up **Saves** first. Items acquired or equipped during play may persist.

**Teleport to zone (solo or co-op host)** opens Zone Select at your chosen destination for one launch. **Back up each player's Saves folder first.** Entering a zone can trigger an autosave.

1. In the launcher, expand **Cheats**, enable **Teleport to zone**, and choose **Zone 1–100**.
2. For solo play, press **PLAY** and open Zone Select. For co-op, set the destination **before** clicking **Host game**, then choose **Multiplayer → Ad Hoc Game → Host Ad Hoc Game**. Guests join normally and leave the cheat off.
3. Check the highlighted zone and confirm **Yes**. In co-op, check the room's **Current Zone** and wait for the full roster before pressing **Start**.

The shortcut uses the game's normal zone transition. To change zones during a run, return to Zone Select. You can scroll to another zone before confirming. While teleport is enabled, **Current Save** can label the chosen destination even before you enter it. The cheat does not mark zones complete.

**Unlock Zones 1-100 (experimental)** is also available when teleport is off. It expands the same list without changing the starting selection.

**Modify attributes** sets individual base stats from 1 to 25. Leave a slider at 0 for normal progression. Equipment can still change the displayed totals. **Back up Saves first.** The game saves changed attributes. Turning the cheat off does not restore previous values.

The checkboxes reset after launching. Back up your saves first because the game can save changes such as a custom karma level. Shortcuts that skip the launcher also skip the cheat controls.

## Custom fog

Custom fog starts off. In the standard Windows Vulkan build, open **F10 → Display → Tune fog** and check **Enable custom fog**. Once you enter a zone, the preview beside the sliders updates while gameplay is paused.

Adjust **Density** up to 350%. **Near mist** controls fog close to your character, **Fog noise** shapes the clouds, and **Film grain** controls the fine speckles. Fog works with the overhead and third-person cameras, including the shoulder view.

![Custom fog in third-person gameplay](docs/book-of-memories-custom-fog.png)

## Display effects

Open **F10 > Display** on Vulkan. Both effects start off. Turn either or both on to show their sliders.

- **CRT television** adjusts bloom strength and radius, vignette, curvature, and scanline strength and count. Enable **Rolling band** for a bright line that travels down the screen. Adjust its speed in passes per minute, width and intensity.
- **Cartoon mode** adjusts shading levels and saturation. Set stroke width, opacity and edge threshold, then tune the rim light intensity, width and angle. Lower stroke opacity if small text gets hard to read.

These effects include the game HUD. Rim lighting follows visible image edges. The F10 menu stays unfiltered. **Reset effects** restores slider defaults and turns off the rolling band while leaving the two main switches as selected.

## Controls

### Controller

With the default bindings, you can use the sticks and buttons for touch prompts.

**Quick heal is on by default.** With the backpack open during gameplay, press **L1 + R1** (Xbox **LB + RB**) to tap the health pack. Release both buttons before using another pack. If you remap the front and rear touch modifiers, use those two buttons together. Exit locked cursor mode first.

You can turn **Quick heal** off or back on under **F10 → Controls**. The game remembers your choice between launches.

Under **F10 → Controls → Buttons**, find **Quick heal** and select **Change** in either column. The keyboard shortcut starts unassigned. A custom gamepad button replaces the combo. Choose **Restore Quick heal combo** to use the two touch buttons again without resetting other bindings.

| Action | Controller |
|---|---|
| Front screen, including character creation and inventory | Click the left stick (L3). Aim with the right stick and move with the left. |
| Rear panel, including Karma powers | Click the right stick (R3). Aim with the right stick. |
| Tap or drag | With a cursor visible, press A/Cross or either trigger. Hold a trigger while aiming to drag. |
| Return to normal controls | Click the same stick again. Clicking the other stick switches panels. |
| Two contact points | On Mac Build 5, only RB/R1 (rear) supports two contacts. On earlier builds, hold LB/L1 for front or RB/R1 for rear. Move both sticks to split the cursor, then hold a trigger and steer each point separately. Release the bumper to exit. |
| Enter a name | Move with the D-pad or left stick. Use A/Cross to add, X/Square to delete, Y/Triangle to change case, Start to finish and B/Circle to cancel. Follow the dialog if confirm and cancel are swapped. |

For a character option that needs a tap, put the front cursor over the option and press a trigger. Close the cursor before using A/Cross to confirm normally. The name keyboard includes English letters, digits, space (SP), hyphen, underscore and period. Tab switches to typing and D-pad down brings back the grid.

### Karma and puzzles

Once the Karma meter has passed a notch, click R3. Hold LB/L1 to put the front cursor over the meter. Tap a trigger to open the powers. Keep holding LB/L1, point at an unlocked icon with the right stick and tap the trigger again. Release the trigger and then LB/L1 to return to rear aiming. If a tutorial opens, click R3 to exit cursor mode, press A/Cross to dismiss it, then click R3 again for single-target aiming.

- For **Barrage** or **Heal Me**, hold a trigger and aim with the right stick. Click R3 again to exit.
- For **Beam** or **Heal You**, hold RB/R1 and move both sticks to separate its endpoints. Hold a trigger while steering them. Releasing RB/R1 ends cursor mode.
- To cancel a power, hold LB/L1 while R3 mode is active, point at the cancel icon and tap a trigger.
- For puzzles, click L3, aim at a piece, hold a trigger and drag directly to the slot. Release the trigger to drop it. If you previously set `touch_cursor_draw_directions`, set it to `0` for free movement.

### Keyboard and mouse

| Vita | Keyboard and mouse |
|---|---|
| Left stick | W A S D |
| Cross | Space |
| Circle | E |
| Square | 1, or left mouse button |
| Triangle | 2, or right mouse button |
| L / R | Left Shift / G |
| Start / Select | Tab / F |
| D-pad | T V Q X (up, down, left, right) |
| Touch screen | Hold Left Alt and use the mouse |

In menus, the arrow keys move, Enter is Cross and Esc is Start. When the game asks for a character name, type it in the text dialog and press Enter or click OK.

| Key | Action |
|---|---|
| Alt+Enter | Toggle fullscreen |
| `-` and `=` (also keypad `-` and `+`) | Volume down and up. The level is remembered. |
| F10 | In-game menu: settings and key bindings |
| F11 | Toggle mouse look during play. Turn it off to move or resize the window freely. Left and right clicks then act as front and rear touch. |
| F1 | Performance display |
| F2 | Change render scale |

To remap **F11**, open **F10 → Controls** and find **Toggle mouse look**. Choose **Change** in the keyboard or controller column and press the key or button you want. The controller shortcut starts unassigned.

If a key or button is already assigned, the menu names the current action. Choose **Cancel** to keep the existing binding or **Reassign** to move it. Reserved shortcuts require a different key.

The mouse look setting is saved between launches. You can also change it under **F10 → Controls**. Hold **Alt** to release the cursor temporarily. If you bind F11 to a game action, that binding takes priority.

## Experimental HUD editor

Open F10 → Display → HUD editor → Edit layout. Drag a group in the preview or select it from the list. Set its size from 50% to 150%. Health and weapon, karma, map and compass, and inventory each have independent positions and scales.

Save layout enables the layout and stores it in Game/settings.ini alongside the existing settings. Resume gameplay to see the result. Turn off Use layout to keep your saved layout while returning to the default. On 16:10 displays choose 16:9 centered. The editor starts disabled. Group detection uses draw positions, so some scenes may behave differently.

## Backpack shortcuts

**F10 → Controls → Backpack → Enable backpack shortcuts** is on by default. Turn it off to disable slot keys, backpack button shortcuts, badges and wheel selection together. Your normal attack bindings work with the bag open again. Saved remaps and the separate Quick heal option stay in place.

Press 9 to open or close the backpack. The starter bag uses 1 for ammo, 2 for health and 3 for repair. As the bag grows, 1 through 4 run left to right along the bottom, and 5 through 8 run right to left along the top. The maximum upgrade has eight item slots and the backpack button. Only visible slots receive shortcuts. Closing the bag restores normal attack bindings.

With a controller, hold **LB** to swap the backpack's LB hint for the buttons assigned to the visible slots. **D-pad Up** uses health, **Left** reloads, and **Right** repairs. **Down, X, Y, A, and B** select weapon slots as you unlock them. In **F10 → Controls → Backpack**, you can change the hold button, remap the slot buttons, or turn off the controller shortcuts.

Scroll to cycle through weapon slots in the open bag. The wheel skips supplies and may land on empty weapon slots. Scrolling is inactive with the starter bag.

Under F10 > Controls > Buttons, change the Backpack slot and Toggle backpack keyboard or controller bindings. Badges follow the inventory layout and show the active controller binding when available, otherwise the keyboard key. Under Controls, turn off Show backpack shortcuts to hide badges or Mouse wheel selects weapons to disable scrolling.

## Building from source

The build tools aren't in this repository. Unpack `python/`, `toolchain/`, `SDL3.dll` and `Project Nativ.exe` from the
[Project Nativ v0.1.5 Windows release](https://github.com/TheLostPantheon/nativ/releases/tag/v0.1.5) into the repository's
top folder. Then build the setup program, which refuses to run if a tracked file looks like game data:

```bash
python/python.exe releases/build_app.py v0.2.0
```

On Linux, use the `python/` and `toolchain/` from Project Nativ's AppImage instead, and run `python/bin/python3` in place of
`python/python.exe`. The result is in `releases/out`. The program's source is in [`releases/app`](releases/app), and
[`releases/make_portable.py`](releases/make_portable.py) lays out the portable folder.

To work on the game itself, add your files and run it in place:

```bash
python/python.exe pipeline/vitarecomp.py firmware <firmware file>
```

```bash
python/python.exe pipeline/vitarecomp.py add <game folder>
```

```bash
python/python.exe pipeline/vitarecomp.py run PCSE00011
```

[`CHANGES.md`](CHANGES.md) lists what differs from Project Nativ. [`docs/NATIV-README.md`](docs/NATIV-README.md) is
Project Nativ's own README, and some of its links point to documents that are only in
[its repository](https://github.com/TheLostPantheon/nativ). The GLSL sources for the shader tables this port changed are in
[`dev/sh-bom/shaders`](dev/sh-bom/shaders).

The [`.gitignore`](.gitignore) keeps your game files, firmware, licences, generated code, builds and saves out of git. Please
don't commit or share any of them.

## Legal

This is an unofficial fan project, not affiliated with or endorsed by Konami, Sony or the game's developers. *Silent Hill* is
a trademark of Konami. Use this only with a copy of the game you own.

This port is based on Project Nativ and is free software under the GNU General Public License, version 2 or (at your option)
any later version: see [`LICENSE`](LICENSE). Third-party code keeps its own licence: see
[`THIRD_PARTY.md`](THIRD_PARTY.md). The setup program also carries Python and the LLVM-MinGW compiler, with their licences
inside it.

## Credits

- [Project Nativ](https://github.com/TheLostPantheon/nativ) for the recompiler, runtime and tools
- [Vita3K](https://github.com/Vita3K/Vita3K), used as a reference for Vita behaviour

Much of this port's code and documentation was written with AI assistance.
