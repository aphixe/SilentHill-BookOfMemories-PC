# Experimental Ad Hoc rooms

Use a trusted Tailscale network, separate saves and the same game build. All players need Tailscale running, with permission to reach one another. No player needs to look up or type an IP address. Open **Multiplayer / Tailscale (experimental)** on the launcher Play page. Use a matching launcher and game runtime built with room support. Existing installations need the updated game runtime as well as the launcher.

## Hosting

1. Select the total number of players, including yourself (2–4).
2. Choose **Host game**, then **Copy invite**. Share the code privately with friends.
3. Leave the launcher open. It starts the game automatically once everyone has connected.
4. Choose **Multiplayer → Ad Hoc Game → Host Ad Hoc Game** in the game, select a zone and wait for the other players. Press the on-screen **Start** button when everyone is ready.

## Joining

1. Paste the host’s invite into the launcher and select **Join game**.
2. Once the game starts and the host has selected a zone, choose **Multiplayer → Ad Hoc Game → Join Ad Hoc Game**. Select the host’s game and confirm.

Choose **Cancel room** to stop waiting. The launcher uses the local Tailscale adapter and does not require Python. It caches two files from your own game archives in `Game/room-cache` to support loading Zone 1. The separate `room.py` command-line helper is for development.

## Test limitations

The code includes the host's Tailscale address and a random token. Treat it as private. The host uses TCP 43759 for seat assignment. Each player uses one UDP port from 43760 through 43763. The host shares the roster of Tailscale addresses with all players. No cloud directory or public port forwarding is required.

If someone disconnects during setup, restart the group with a new code. Late joins and host migration are unsupported. Local tests with repeated addresses do not verify connectivity between PCs. Use a real-time clock for headless multiplayer. Identical deterministic clocks can cause simultaneous joins to fail.
