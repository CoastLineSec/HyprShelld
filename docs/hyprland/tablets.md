# Map a touchscreen or drawing tablet

[User guide](../index.md) · [Input](../input.md)

Check your connector name and logical screen arrangement in [Displays](../displays.md).
Use **Input → Global** for shared behavior and [Device profiles](devices.md)
for individual hardware. A checked device override takes precedence.

## Select a screen

On 0.57.2, open **All Hyprland options → Input & Gestures**. Pick a
connected display or type a saved connector such as `DP-1` and save the category.

| Option | Special values |
| --- | --- |
| `input:touchdevice:output` | `[[Auto]]` detects a display. Empty disables detection. |
| `input:tablet:output` | `current` follows the active display. Empty covers the layout. |

The earlier catalog leaves these controls read-only. In a device profile,
clearing **Override** restores inheritance. An explicitly empty value can
change the mapping.

## Draw on a smaller region

1. In **Input → Global** turn **Relative tablet motion** off for absolute
   positioning. Relative mode keeps your saved region for later.
2. Set **Mapped position X** and **Y** in logical screen coordinates.
   With a selected display these are offsets inside it. Without one you
   can enable **Exact layout position** to enter compositor coordinates.
3. Set both **Mapped width** and **Mapped height**. Leave both at zero for
   the full area. A negative dimension reverses that axis.
4. Choose **Save & apply** and try drawing at each corner.

If the pen lands in the wrong corner, check rotation. Global transform codes
0–3 mean normal, 90°, 180° and 270°. Codes 4–6 flip first, then rotate
0°, 90° or 180°. Profiles also allow 7 for flipped 270° and −1 to skip
matrix assignment. Use 0 to explicitly return to normal.

## Crop the physical surface

Search for `input:tablet:active_area_position` and `input:tablet:active_area_size`.
These use millimeters, up to 500 per axis. After resetting the size to zero,
reconnect the tablet or start a fresh session if the old crop persists.

Search for `input:tablettool:` to adjust eraser and pressure settings. Support
depends on the physical tool. A successful reload alone can't confirm how
the pen responds.
