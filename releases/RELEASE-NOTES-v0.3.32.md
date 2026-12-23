## Zone 5 Butcher crash fix

Thanks to [Steve for the detailed follow-up on issue #15](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/15#issuecomment-7897366059). On US 1.00, the game could skip one invalid rendering callback and then exit with error code 2 at the next one. The runtime now skips the same invalid value at that second optional call. Valid callbacks still run.

Testing also uncovered a separate error code 2 in Zone 5. If the game has already disabled an object and its notification function is missing, the game now continues to the next object.

This release also includes the US 1.00 physics and callback fixes from v0.3.31-rc.1. Other Zone 18 crashes remain under investigation.

### Testing

Across muted, headless Windows tests with a copied US 1.00 save, the character died, the white fade cleared, Retry reloaded Zone 5, and the Butcher was defeated. The game displayed “Mission Completed” and the character left the room. The intermittent callback failure was covered separately by replaying the values in Steve’s report. We did not reproduce a persistent white screen or verify the fight on Linux.

### Updating

Back up your saves using **Saves → Export**. Download the installer for your platform and rebuild with your own game files. Reselect your matching update and DLC. On Linux, mark the installer executable first.
