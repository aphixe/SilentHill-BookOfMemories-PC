### Optional US update 1.01 and Expansion Pack

You can keep playing the original US game, use the v1.01 update on its own, or install v1.01 with the Expansion Pack. Thanks to everyone following [#5](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/5) and to the players who shared saves and crash logs.

1. Back up your **Saves** folder. Choose a separate install folder if you want to keep your original installation and saves intact.
2. Run setup and select your Vita firmware and original US **PCSE00011 v1.00** game folder.
3. Leave the optional fields empty for v1.00. For v1.01, choose your separate **patch/PCSE00011** folder.
4. To add the Expansion Pack, also select your **SILENTHILLBOOKD1** backup. Setup requires the update and matching DLC license. If automatic detection fails, select your own license file.

When rebuilding in place, reselect the update and DLC you want to keep. Setup preserves your saves and settings. The downloads contain the port and build tools. Supply your own game, update, DLC, license and firmware locally.

### Fixes and testing

- Fixed a crash when skipping the intro after creating a character. The renderer now skips draws submitted after a scene has closed.
- Added checks for two v1.01 crash paths in Zone 7 involving an uncached material and a render packet missing its type. The renderer can skip the affected work and resume on the next valid submission. Loading delays remain unchanged.
- The renderer now checks both active shader programs before drawing. This covers a missing vertex program seen after a failed material switch in Zone 7.
- Fixed a separate v1.01 crash seen in Zone 5 when checking a list of objects. If a lookup returns no object, the check can now continue to the next entry.
- On Windows, we tested all three installation options in Zone 1. With v1.01 and the Expansion Pack we also created and reloaded a Raver character, completed the Zone 5 Butcher mission, and fought the armored Double Head and Butcher in Zone 7. These were headless tests using recorded and manually directed controller inputs on copied saves. We haven't tested the full campaign or every DLC item.

If you hit a problem, please save **Game/session.log** before launching again. Reply with the zone, what you were doing, and whether you installed the update and DLC. Please keep game files and licenses out of reports.
