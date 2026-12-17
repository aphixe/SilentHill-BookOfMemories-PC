### Zone 7 crash after the Steel dog fight

The new [session log](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10#issuecomment-7788517213) showed a missing callback during object cleanup. The port now continues with the remaining cleanup steps when that specific callback is absent. The existing shader fix still applies.

### Menu performance

The 3D menu now reads one of its render targets directly on the GPU. Previously the port transferred this texture to CPU memory every frame to reorder its color channels. In a muted, offscreen Windows test, the transfer disappeared and the sampled steady menu frames dropped from a median of 42 ms to below the 35 ms logging threshold.

The [slow intro and menu report](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/11) remains open. The test did not reproduce the player's sustained two-second frames or resolve the slow 2D intros.

Back up your saves, then run the new installer and rebuild in your existing installation folder. Use your own US game files (PCSE00011 version 1.00) and Vita firmware.
