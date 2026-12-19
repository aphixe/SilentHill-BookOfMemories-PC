## XInput and third-person camera controls

- The third-person camera polls the active controller every frame, including when you hold the right stick steady. Windows uses SDL’s XInput support for compatible controllers.
- Press **F3** to switch views. Exit touch cursor mode before using the right stick to look around.
- Open **F10 → Controls → Right stick sensitivity** or the quick Controls menu. Choose **0.10× to 5.00×** for horizontal and vertical camera speed. **1.00×** restores the original speed. The game saves your choice automatically. Mouse, keyboard and touch cursor speeds stay unchanged.

### Tested on Windows

We used a physical Xbox Series X controller connected over Bluetooth through XInput in headless gameplay. At full right stick deflection, camera rotation measured about 74°/s at 0.50×, 148°/s at 1.00× and 296°/s at 2.00×. The character kept facing the same direction and the camera stopped on release. This hardware test covered Windows only.

### Updating

Back up **Saves** and rebuild with the v0.3.20 installer for your platform using your own US game backup and firmware. Reselect any patch and DLC you use. On Linux, mark the installer executable before running it.

[Camera controls and setup](https://github.com/aphixe/SilentHill-BookOfMemories-PC#experimental-third-person-camera)
