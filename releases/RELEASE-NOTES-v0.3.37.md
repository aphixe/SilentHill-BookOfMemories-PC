## Butcher encounter fixes for US 1.01

This release addresses two crashes in the [logs attached to issue #17](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/17#issuecomment-8047142417). Both occurred in the Butcher room on PCSE00011 with update 1.01.

- The audio queue now skips an empty event and continues processing the next one.
- If the renderer cannot allocate a fragment shader variant, it now returns the failure to the graphics library so the game can skip the affected draw and retry later. This applies only to the allocation that triggered the reported error at psp2rend.cpp line 673.

The reported failure paths passed focused tests. We have not confirmed the exact cleaver throw in gameplay. US 1.00 and European game behavior are unchanged. The Windows VR preview remains a separate download.

### Updating

Back up your saves with **Saves → Export**. Put the new Setup beside your **Game** and **Saves** folders. Choose **Update this install** and rebuild in the same folder with your own game files. Select the same 1.01 update and any DLC you were using. On Linux, mark Setup executable first.

If the room still freezes, please copy **Game/session.log** before restarting. If you already restarted once, also copy **Game/session.prev.log**. Remove personal details and attach the logs to [issue #17](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/17) with the zone and what was happening.
