This release handles the null virtual call at `0x8131fe51` reported in the [v0.3.3 Butcher crash log](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/8#issuecomment-7778867289). When the type comparison's virtual getter is missing, it takes the game's existing false return path.

Run the installer and rebuild in your existing installation folder to keep your saves and settings. Use your own US game files (PCSE00011 version 1.00) and Vita firmware.
