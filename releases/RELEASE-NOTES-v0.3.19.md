## LAN multiplayer and third-person camera fixes

**Playing on the same home network? You no longer need Tailscale.**

- **Host on LAN** is the default. Use a trusted home Wi-Fi or Ethernet network with all players on the same private IPv4 subnet. No Tailscale account, internet connection or IP entry is needed for this mode. LAN traffic is unencrypted. Avoid public Wi-Fi and guest networks that isolate devices.
- **Host on Tailscale** is for players who can reach each other over Tailscale. All players need Tailscale running for this mode.
- **Join game** detects the network from the invite code, regardless of the host selection on the guest’s launcher.

1. Open the launcher and expand **Multiplayer / LAN or Tailscale (experimental)**. On Linux, open the launcher without `--play`.
2. Choose **Host on LAN** or **Host on Tailscale**. Set **Players including you** to the exact group size (2–4). Click **Host game**, then **Copy invite**. Send the same 27-character code privately to each guest. Keep the launcher open.
3. When all seats fill, the game launches automatically. Choose **Multiplayer → Ad Hoc Game → Host Ad Hoc Game** and select a zone. Start with Zone 1 for testing.

Guests paste the code and click **Join game**. In **Multiplayer → Ad Hoc Game**, select **Join Ad Hoc Game** and choose the host’s room. The host then selects **Start**.

**Camera** — Press **F3** to switch views. The right stick now turns the third-person camera independently of character facing. **I/J/K/L** also use physical key positions as a fallback. **Home** recenters the view. Exit touch cursor mode before using the stick to look around.

## Updating

Back up **Saves**. Everyone should rebuild the launcher and runtime with the matching v0.3.19 installer, their own US game backup and firmware. Reselect any patch and DLC and use matching content. On Linux, mark the installer executable before running it.

Four headless Windows sessions on one PC reached Zone 1 and synchronized movement over LAN without Tailscale. Camera tests used simulated inputs on US v1.00 and v1.01. Separate PCs, Linux and Steam Deck gameplay and physical Xbox controller input still need confirmation.

[Setup and troubleshooting](https://github.com/aphixe/SilentHill-BookOfMemories-PC#experimental-multiplayer)
