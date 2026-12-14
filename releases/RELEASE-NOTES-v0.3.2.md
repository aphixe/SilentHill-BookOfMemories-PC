This release adds a workaround for the [Butcher encounter crash in issue #6](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/6). When the game calls address zero at the reported query, it now keeps the zero result it prepared before the call. Other invalid calls still produce diagnostics.

Starting minimized now delays overlay setup until the graphics driver provides a valid display format.

The reported register pattern was tested in isolation. The encounter itself and Steam Deck gameplay remain unverified. If the crash persists, please attach the new Game/session.log to issue #6.

Run the new installer and rebuild in your existing installation folder to keep your saves and settings. You need your own US game files (PCSE00011 version 1.00) and Vita firmware.
