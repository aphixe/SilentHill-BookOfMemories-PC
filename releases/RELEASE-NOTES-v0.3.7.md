### Zone 7 crash after the Steel dog fight

The new [session log](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10#issuecomment-7788517213) showed a missing callback during object cleanup. The port now continues with the remaining cleanup steps when that specific callback is absent. The existing shader fix still applies.

### Menu performance

The [slow menu report](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/11) remains open. A headless Windows test reproduced the brief CPU rendering fallback when the 3D menu appeared. It did not reproduce the sustained slowdown in the report.

Back up your saves, then run the new installer and rebuild in your existing installation folder. Use your own US game files (PCSE00011 version 1.00) and Vita firmware.
