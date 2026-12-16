### Fatal rendering error after the Steel dog encounter

I reproduced a fatal `sceGxmDraw` screen at `psp2rend.cpp:4874` in Zone 7 after fighting armored Double Heads in “Destroy Steel First.” The error followed a failed attempt to create a fragment shader. The renderer now leaves the failed entry out of its cache and skips draws that need the missing shader. An affected effect may be absent until the shader becomes available.

### Gameplay checks

- [Steel dog report #10](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10) — On a copy of the reporter's save, the patched Windows build got through combat, left the room and crossed the bridge. The optional mission failed on that run. The original report had no log, so the exact cause of the player's crash is still unknown.
- [Zone 5 report #9](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/9) — The Butcher fight ended with “Mission Completed” and the character left the room on both v0.3.5 and this build. The earlier uniform upload error didn't recur. These tests used a different player's save and scripted controls.

In a separate test, all six simulated shader creation failures succeeded on retry. Forcing missing fragment programs for ten frames still produced errors in two other draw paths, but gameplay resumed. The release contains no simulated failures.

Back up your saves, then run the new installer and rebuild in your existing installation folder. Use your own US game files (PCSE00011 version 1.00) and Vita firmware.
