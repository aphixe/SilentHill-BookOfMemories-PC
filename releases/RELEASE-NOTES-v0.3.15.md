### Controller support

You can now create and name a character, use Karma abilities and drag puzzle pieces with a standard controller. Thanks to everyone following [issue #1](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/1).

With the default bindings, you can use the sticks and buttons for touch prompts.

| Action | Controller |
|---|---|
| Front screen, including character creation and inventory | Click the left stick (L3). Aim with the right stick and move with the left. |
| Rear panel, including Karma powers | Click the right stick (R3). Aim with the right stick. |
| Tap or drag | With a cursor visible, press A/Cross or either trigger. Hold a trigger while aiming to drag. |
| Return to normal controls | Click the same stick again. Clicking the other stick switches panels. |
| Two contact points | Hold LB/L1 for front or RB/R1 for rear. Move both sticks to split the cursor, then hold a trigger and steer each point separately. Release the bumper to exit. |
| Enter a name | Move with the D-pad or left stick. Use A/Cross to add, X/Square to delete, Y/Triangle to change case, Start to finish and B/Circle to cancel. Follow the dialog if confirm and cancel are swapped. |

For a character option that needs a tap, put the front cursor over the option and press a trigger. Close the cursor before using A/Cross to confirm normally. The name keyboard includes English letters, digits, space (SP), hyphen, underscore and period. Tab switches to typing and D-pad down brings back the grid.

### Karma and puzzles

Once the Karma meter has passed a notch, click R3. Hold LB/L1 to put the front cursor over the meter. Tap a trigger to open the powers. Keep holding LB/L1, point at an unlocked icon with the right stick and tap the trigger again. Release the trigger and then LB/L1 to return to rear aiming. If a tutorial opens, click R3 to exit cursor mode, press A/Cross to dismiss it, then click R3 again for single-target aiming.

- For **Barrage** or **Heal Me**, hold a trigger and aim with the right stick. Click R3 again to exit.
- For **Beam** or **Heal You**, hold RB/R1 and move both sticks to separate its endpoints. Hold a trigger while steering them. Releasing RB/R1 ends cursor mode.
- To cancel a power, hold LB/L1 while R3 mode is active, point at the cancel icon and tap a trigger.
- For puzzles, click L3, aim at a piece, hold a trigger and drag directly to the slot. Release the trigger to drop it. If you previously set `touch_cursor_draw_directions`, set it to `0` for free movement.

### Updating and testing

Run the installer and rebuild with your US game and firmware. Reselect the v1.01 update and Expansion Pack if you use them. Back up your saves first. On Linux and Steam Deck, make the installer executable before running it.

Simulated Windows controller inputs completed Zone 1 on a fresh save. After adjusting diagonal movement, we replayed all four urn drags in input tests at 30, 60 and 120 Hz. Combat tests used copied saves and locked Karma to check Barrage, Beam, Heal Me and Heal You. Third-tier powers, physical controllers and Linux gameplay remain unverified. [Zone 7 crashes](https://github.com/aphixe/SilentHill-BookOfMemories-PC/issues/10) remain under investigation.
