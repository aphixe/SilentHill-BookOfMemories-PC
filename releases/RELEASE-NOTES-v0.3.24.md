## Europe v1.01 and Expansion Pack

Setup now supports the European **PCSB00115** update and Expansion Pack. The base game still works on its own.

1. Back up **Saves**. Run the new installer and choose your firmware and original `ux0/app/PCSB00115` v1.00 folder. An existing Project Nativ `PCSB00115/app0` folder also works.
2. Under **Europe update v1.01**, select `ux0/patch/PCSB00115`.
3. For the optional Expansion Pack, select `ux0/addcont/PCSB00115/SILENTHILLBOOKD1`. Setup checks the extracted data. If a license is needed, use your matching DLC license.
4. Confirm **Europe v1.01 with the Expansion Pack** or **Europe v1.01 without DLC**, then click **Install**. To upgrade an existing European installation, choose its folder and reselect the content you want to keep.

No separate Project Nativ run is required. Use matching regions and keep your original files separate. The DLC requires v1.01. US support remains available.

Windows and Linux installers are included.

### Linux testing under WSL 2

The Linux installer built European v1.01 with the Expansion Pack on Ubuntu under WSL 2. The game recognized the DLC, opened its data file, loaded a copied save and reached Zone 1. The headless test completed 7,800 frames at 960×544 without crashing.

WSL used llvmpipe for software Vulkan rendering. Hardware-accelerated Linux performance, Steam Deck gameplay and a full playthrough remain unverified.
