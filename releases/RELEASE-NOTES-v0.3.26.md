## Butcher crash fixes

- **Zone 5 ([#15](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/15))** - When the audio event manager queries a missing object, the game can now keep its default result instead of stopping with error code 2 at the unresolved call seen in the report.
- **Stage 9 ([#10](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10))** - Skip the specific invalid optional callback seen in the attached session log and continue the remaining rendering work.

### Updating

Back up **Saves**. Run the new Windows or Linux installer, choose your game backup and reselect the matching update and DLC you use. Rebuild the game in your installation folder. On Linux, mark the installer executable first.

### Testing and known limits

We reproduced both logged stops with controlled fault injection in the previous Windows US 1.00 runtime. Both tests continued rendering with the fixes. Regression tests covered US and European 1.00 and 1.01 address mappings. We have not confirmed full boss clears on the reporters' saves. The Stage 9 workaround does not establish what corrupted the callback. Separate freezes and shader errors remain under investigation.

If a crash returns, save a copy of **Game/session.log** before relaunching and attach it to your issue with your region, game version and what happened just before the crash.
