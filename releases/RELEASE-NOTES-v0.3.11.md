### Green speckles on characters and scenery

Fixed a rendering error that could turn highlights green on skin, clothing and nearby surfaces, as reported in [issue #11](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/11#issuecomment-7821014148). The renderer now preserves the packed color bytes when the game reads them back for lighting. This also avoids copying that buffer through system memory each frame.

The shader warm-up includes the new rendering path. Loading delays and frame pacing are unchanged from v0.3.10.

### Testing and updating

We replayed two gameplay captures at 1× and 3× on Windows 11 with an RTX 4080. The green speckles cleared in the test scenes, and the green HUD elements kept their original colors. Confirmation on the reported Windows 10 and RTX 5060 setup is still welcome.

Back up your saves, run the new installer and rebuild in your existing installation folder using your own US game files (PCSE00011 version 1.00) and Vita firmware. If you still see the issue, please attach a screenshot, your render scale and a fresh `Game/session.log` to issue #11 before launching again.
