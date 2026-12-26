## Quicker loading for US 1.01 (PCSE00011)

The game opens the same archives hundreds of times during loading. This build cuts the wait per open from 30 ms to 2 ms. US 1.00 and European settings are unchanged.

| Loading screen | Previously | v0.3.39 setting |
|---|---:|---:|
| After the logos | 37.71 s | 5.31 s |
| After character creation | 47.75 s | 9.16 s |
| Zone 1 after the intro | 52.14 s | 10.38 s |
| Zone 7 from a save | 67.92 s | 10.74 s |

The first three loads totaled 24.84 seconds, down from 137.60. These are single local headless comparisons with uncapped rendering, fixed clocks and dummy audio. Times exclude logos, menus and story playback. Tests reached initial movement. Your results may vary.

### How to update

Back up Saves. Place the new Setup beside Game and Saves, choose **Update this install** and rebuild with your usual game files, update and DLC. On Linux, mark Setup executable first.

### Help wanted with the Zone 7 Butcher crash

This remains our biggest known issue. One test made it past the fight but crashed at the next door. We keep hitting cybersecurity restrictions with AI debugging tools and could use help comparing gameplay reports. [Download the Markdown guide and AI prompt](https://raw.githubusercontent.com/aphixe/SilentHill-BookOfMemories-PC/v0.3.39/docs/Butcher.md) and [post your results on #17](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/17). Please tell us if you can move in the next room, even when everything works.
