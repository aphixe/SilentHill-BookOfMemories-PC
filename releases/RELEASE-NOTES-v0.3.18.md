### Experimental multiplayer for 2–4 players

Thanks to @ShoahKahn for suggesting LAN multiplayer in [#7](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/7).

- Open **Multiplayer / Tailscale (experimental)** in the launcher. The host chooses the group size and shares one private 27-character code. Guests paste it and select **Join game**.
- Everyone needs Tailscale connected with access to the other players. The game launches when all seats fill. In the game, use **Multiplayer → Ad Hoc Game** to host or join, then press **Start** on the host once everyone is listed.
- [Read the Tailscale setup and invite guide](https://github.com/aphixe/SilentHill-BookOfMemories-PC/blob/v0.3.18/README.md#experimental-multiplayer-with-tailscale). Solo play still works without Tailscale.

### Testing and limitations

Four headless Windows copies on one PC joined the same lobby, entered Zone 1 and synchronized movement using US v1.01 with the Expansion Pack. We still need tests between separate computers and on Linux and Steam Deck. Late joins, reconnects and host migration are unsupported.

Please try Zone 1 with friends. If a connection or load fails, save **Game/session.log** before restarting. Include player count, operating systems, game versions and the step that failed. Remove private information and keep invite codes out of reports.

### Updating

Back up **Saves**. Run the new installer and rebuild in your existing folder with your own US game and firmware. Reselect the v1.01 update and Expansion Pack if you use them. Both the launcher and game runtime changed. On Linux and Steam Deck, make the installer executable first.
