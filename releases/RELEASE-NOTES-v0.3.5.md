### Butcher encounter and shader uploads

The renderer now skips a shader upload when it has no destination buffer for the current draw. This covers both upload paths reported in [#9](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/9). The next draw can use its own buffer normally.

In a Windows test with scripted input and a copy of the [#8 save](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/8), the character entered the Zone 7 room, defeated the Butcher, crossed the bridge and continued into another room without a crash. The optional “Destroy Steel First” objective failed in that run. The test logged a missing fragment buffer and the earlier type query fallback. The exact Zone 5 failure and the separate Steel dog report remain unconfirmed.

### Updating

Run the new installer and rebuild in your existing installation folder to keep your saves and settings. Use your own US game files (PCSE00011 version 1.00) and Vita firmware. Back up your saves before updating.
