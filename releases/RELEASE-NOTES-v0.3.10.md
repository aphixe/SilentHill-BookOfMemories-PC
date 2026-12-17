### Menu and gameplay performance

- The menu blur now runs on the GPU. This removes a software rendering fallback seen in [the intro and menu report](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/11).
- The game prepares 124 recorded shaders and 124 pipeline configurations from your own game files. It also learns from local play. This replaces broad prediction that could build thousands of unused variants during startup.
- Faster texture transfers reduce the time spent copying and converting effects during combat.
- Slow-frame logs now show file-open delays separately from disk reads. The existing loading delay remains in place for compatibility, so some loading screens may still be long.

### Test results

On Windows 11 with an RTX 4080, the intro ran at about 30 FPS and the settled menu at 60 FPS at both 1× and 3×. In a separate uncapped Zone 7 replay, average frame time during the measured combat sequence dropped from 27.6 ms to 9.0 ms. The Windows 10 and RTX 5060 setup in issue #11 still needs confirmation.

### Updating

Back up your saves, then run the new installer and rebuild in your existing installation folder with your own US game files (PCSE00011 version 1.00) and Vita firmware. F1 shows performance and F2 cycles render resolution.

If a problem persists, save `Game/session.log` before launching again. Attach it to the existing issue with the stage or screen where the problem occurred.
