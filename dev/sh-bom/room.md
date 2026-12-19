# Experimental Ad Hoc rooms

Open **Multiplayer / LAN or Tailscale (experimental)** in the updated launcher. Everyone needs the matching game runtime. Each person uses their own save.

- **Host on LAN** is the default. Use a trusted home Wi-Fi or Ethernet network with all players on the same private IPv4 subnet. No Tailscale account, internet connection or IP entry is needed for this mode. LAN traffic is unencrypted. Avoid public Wi-Fi and guest networks that isolate devices.
- **Host on Tailscale** is for players who can reach each other over Tailscale. All players need Tailscale running for this mode.
- **Join game** detects the network from the invite code, regardless of the host selection on the guest’s launcher.

## Hosting

1. Select the total number of players, including yourself (2â€“4).
2. Choose **Host game**, then **Copy invite**. Share the code privately with friends.
3. Leave the launcher open. It starts the game automatically once everyone has connected.
4. Choose **Multiplayer â†’ Ad Hoc Game â†’ Host Ad Hoc Game** in the game, select a zone and wait for the other players. Press the on-screen **Start** button when everyone is ready.

## Joining

1. Paste the hostâ€™s invite into the launcher and select **Join game**.
2. Once the game starts and the host has selected a zone, choose **Multiplayer â†’ Ad Hoc Game â†’ Join Ad Hoc Game**. Select the hostâ€™s game and confirm.

Choose **Cancel room** to stop waiting. The launcher does not require Python. It caches two files from your own game archives in `Game/room-cache` to support loading Zone 1. The separate `room.py` command-line helper is for Tailscale development only.

## Test limitations

The code includes the host's network address and a random token. Treat it as private. Check that local firewall rules allow the launcher and game on the trusted network. No router port forwarding is needed. The host uses TCP 43759 for seat assignment. Each player uses one UDP port from 43760 through 43763. The host shares the roster of network addresses with all players. No cloud directory or public port forwarding is required.

If someone disconnects during setup, restart the group with a new code. Late joins and host migration are unsupported. Local tests with repeated addresses do not verify connectivity between PCs. Use a real-time clock for headless multiplayer. Identical deterministic clocks can cause simultaneous joins to fail.
