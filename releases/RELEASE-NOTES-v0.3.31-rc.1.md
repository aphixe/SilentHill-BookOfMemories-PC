## Zone 18 crash testing for Windows

This opt-in prerelease addresses several crashes reported in [issue #10](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10), including a physics callback failure during Zone 18 testing on US 1.00.

**Back up your saves first.** In the launcher, choose **Saves → Export**. Run the Windows setup below in a separate folder and rebuild using your own game files and matching update and DLC. The previous [stable release](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.30) remains available.

### What we verified

A simulation of the recorded physics fault passed. Two headless Zone 18 replays using copies of the reported save, one with FXAA on and one with it off, passed the previous crash point at frame 72,902 and ended cleanly at frame 73,802.

The encounters differed between runs. We still need confirmation that attacking Schism in a slow trap works in the reported fight. These tests do not establish that FXAA changes the crash risk.
