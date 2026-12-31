# Linux quick updates

This update is for Linux and Steam Deck. [Windows users can download v0.3.48 here](https://github.com/aphixe/SilentHill-BookOfMemories-PC/releases/tag/v0.3.48).

**Upgrading from v0.3.48 or earlier?** Run full setup once to create the local build cache. Allow about 1 GB of extra space for the cache. Then use Quick update for future compatible patches.

Download the newer AppImage or standalone Linux installer and open it. Close the game first. In **Where to install**, choose the existing folder containing **Game** and **Saves**. If setup opens on the Play screen, click **Update this install** first. Choose **Quick update**. The default AppImage location is selected automatically.

Quick update keeps the installed edition, game update, DLC, settings, HD textures and saves. It skips firmware processing, game import, analysis and code generation. It checks the compiled objects, recompiles changed runtime files and links the game. Installing a different game update, changing DLC or changing region still requires the full setup form.

Installations made with v0.3.48 or earlier need one full rebuild with firmware, base game and any update and DLC to create the cache. Later compatible builds use the hidden **.book-build** folder in the install. Keep that folder with the game when moving it. Removing it frees space but requires another full build for the next update. It contains locally generated code and compiled modules. Keep it private and do not share it.

If the cache is incompatible or damaged, return to the full form and reselect your original files. Back up saves before updating.
