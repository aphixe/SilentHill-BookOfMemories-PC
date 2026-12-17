### Intro and menu frame pacing

This update addresses renderer contention seen in [the slow intro and menu report](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/11). The window releases the renderer lock while waiting for a display buffer. When presentation is slow, it gives the game time to draw before repeating the old frame. A fresh frame can still be shown immediately.

On an RTX 4080 under Windows 11, the intro ran at about 30 FPS and the settled 3D menu at 60 FPS with 3x rendering. Separate tests simulated slow display submissions. The reported Windows 10 and RTX 5060 setup still needs confirmation.

### Updating

Back up your saves, then run the new installer and rebuild in your existing installation folder using your own US game files (PCSE00011 version 1.00) and Vita firmware. F1 shows performance and F2 cycles render resolution.
