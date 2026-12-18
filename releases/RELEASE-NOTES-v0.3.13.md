### Zone 5 crash after the Butcher fight

This release targets the exit with code 2 reported in [#9](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/9) while heading toward the end of Zone 5 on the original US v1.00 game. When the audio thread encounters the specific missing callback from that report, the game now keeps the default result and continues.

The new code passed a regression test using the values from the crash log. A headless Windows replay reached Zone 5 and retried after death. We still need confirmation from someone who can play through the end of the zone with sound on. If it crashes, please save **Game/session.log** before restarting and share it in #9 after removing personal details.

### Updating

Back up **Saves** and run the new installer to rebuild the game. Select your own US base game and firmware. If you use the optional v1.01 patch or Expansion Pack DLC, reselect them during setup. The DLC requires the patch and matching license.

[Possible Zone 7 crashes](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10) remain under investigation. The Linux installer is for x86-64 Linux and Steam Deck. Make it executable before running it. Linux gameplay was not tested for this release.
