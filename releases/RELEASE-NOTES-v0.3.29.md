## CRT television and cartoon shaders

Open **F10 > Display**. Both modes start off with their sliders hidden. Enable either one or stack them together. Your settings are preserved when you switch a mode off.

- **CRT television** adds adjustable bloom, vignette, curvature and scanlines. The optional rolling band travels down the screen at your chosen speed, width and intensity.
- **Cartoon mode** adds stepped shading, saturation, strokes and directional rim lighting. Adjust stroke width, opacity and edge threshold, plus rim strength, width and angle.

The Vulkan filters apply to the game and its HUD. Rim lighting follows visible edges. The F10 menu stays clear.

Back up **Saves**, then rebuild with the new installer. Reselect your matching update and DLC if installed. On Linux, mark the installer executable first.

### Verification

We tested CRT alone, cartoon alone and both stacked using the native Vulkan rendering pass on Windows and Linux under WSL. Headless, muted tests used the same captured gameplay frame on both systems. The rolling band moved down by the same distance on both. We also checked the F10 menu in a headless Windows game run.
