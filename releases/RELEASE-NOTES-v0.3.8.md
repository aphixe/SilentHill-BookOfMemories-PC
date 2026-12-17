### Updating

Back up your saves, run the v0.3.8 installer, and rebuild in your existing installation folder using your own US game files (PCSE00011 version 1.00) and Vita firmware.

### Steel dog encounter

The [v0.3.7 report](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10#issuecomment-7807626930) showed a Vulkan pipeline failure with missing shader data. The renderer now skips the affected draw before submitting it to the GPU. A Windows test with a copy of the reported save reached the next room. The exact error did not recur during gameplay, so confirmation from affected players is still needed.

### Intro and menu performance

This version updates the runtime and recompiler to Project Nativ v0.1.6, preserves the lighting fix, and reduces compilation time for unusually large functions. Slow sessions now log thread and renderer wait times. The [reported slowdown](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/11) remains under investigation.

If either issue persists, please attach a fresh Game/session.log to the existing issue before relaunching. If you already restarted once, include Game/session.prev.log too.
