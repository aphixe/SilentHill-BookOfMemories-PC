## Stage 13 audio crash fix

Thanks to [Sephira1987](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10#issuecomment-7893837849) for the save and log. The reported third-room crash occurred when the audio event manager tried to call an invalid method. The game now keeps the audio query's default result when the receiver and method match this corruption pattern.

**Back up Saves** and rebuild with the new Windows or Linux installer. Reselect your matching update and DLC if installed. On Linux, mark the installer executable first.

### Verification

Replaying the reported call on Windows produced error code 2 with v0.3.27. The patched build continued rendering. Regression tests for both regions and both game versions passed on Windows and Linux under WSL.

In a separate headless, muted Windows run with the supplied US v1.00 save, we cleared the third room's challenge in Zone 13 and entered the fourth room. The invalid call did not occur naturally during this run. The fix handles the reported call pattern. The source of the corrupted value remains unknown.
