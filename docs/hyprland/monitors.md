# Arrange two or more displays

[User guide](../index.md) · [Displays](../displays.md)

The preview on **Settings → Displays & sound → Displays** shows the
screens Hyprland actually detects. Start with **Refresh** before editing.

## Extend the desktop

1. Select the first screen, enable it and choose a resolution and refresh
   rate. **Preferred** is a useful starting point. You can also select
   the highest refresh rate, highest resolution or widest mode.
2. Choose the scale and orientation. **Exact display scale** accepts
   values from 0.25. A scale of 1.5 corresponds to 150%.
3. Select the second screen. For an automatic arrangement, choose the
   direction and alignment. For explicit placement, drag it next to the
   first screen or enter its logical position.
4. Align the edges where you want the pointer to cross. Check that you
   have one card for every connected display.
5. [Test and confirm](../displays.md#test-keep-or-revert-changes) the layout.

## Position a display precisely

The canvas uses logical pixels after scale and rotation. A 3840 × 2160
screen at 200% occupies 1920 × 1080 logical pixels. The bar and dock do
not reduce this rectangle. **Estimated** means Hyprland has yet to resolve
an automatic position, mode or scale for this layout.

- Drag to line up edges or centers. Guides appear within 8 canvas pixels
  and stay attached up to 12 pixels. **Shift** bypasses snapping and
  **Esc** cancels the drag.
- Click a screen on the canvas and press an arrow key to move it by one
  logical pixel. For exact placement, clear **Arrange automatically** and
  enter **X** and **Y** below the canvas. Negative positions are valid.
- Leave a shared edge for pointer travel. A gap is allowed, but the
  pointer cannot cross it directly. Overlapping screens and a lone point
  of contact block testing. Use a mirror for duplicate content.
- Use the numbered selectors to configure disabled displays and mirrors.
  Only independent, enabled screens attract snapping.
- If the connected layout changes, check the refreshed draft before
  testing. A new inventory can invalidate earlier edits and undo history.

## Mirror a screen

On the display that should show a copy, open **Show advanced settings**
and select an enabled independent display as its mirror target. A mirror
follows the target's position. A display cannot mirror itself, a disabled
screen or another mirror.

## Tune color and refresh

Advanced display controls include variable refresh rate, bit depth, color
management, wide color, HDR, ICC profile path, SDR transfer, brightness,
saturation and luminance metadata. You can also reserve space along each
edge. Change one group at a time and verify it on the actual panel.
The SDR controls affect the rendered image. Use **Brightness** to adjust
the backlight.

**Reset this display** prepares safe values for this screen. **Discard
draft** returns all connected screens to the saved layout. Neither changes
the live layout until you test.

## When a display connects or disconnects

Settings builds a fresh draft when the connected screens change. Review
your choices again before testing. If a cable disconnects during a test,
HyprShelld attempts to restore the last confirmed layout.

Newly detected screens start with suggested values. Keeping a test updates
the connected outputs while preserving saved rules for disconnected screens
and rules matched by display description.

## When a test is blocked

| Message or symptom | Next step |
| --- | --- |
| Display settings unavailable | Check that the [session is supported](options.md#check-the-session). Refresh when the compositor service returns. |
| Take control | [Review what changes](../displays.md#before-the-first-change-take-control) before confirming. |
| Other settings waiting to apply | **Apply pending changes** affects the whole compositor. Wait for verification or finish the requested sign-in. |
| Shared visual settings changing | Wait for borders and spacing to finish synchronizing. |
| Another test active | Use the original window or wait for its timeout. Other windows cannot confirm it. |
| Restored from the last known good copy or safe defaults | Review the entire layout before editing. |
| Read-only or unexpected entrypoint change | Preserve the files. Review [recovery guidance](../troubleshooting.md) before changing anything. |

If rollback fails verification, **Display recovery needs attention** appears.
Check the live layout and wait while HyprShelld retries. If the message
names a path, preserve the files and correct the reported problem. If it
asks you to restart the service, open **Desktop services** in Settings and
choose **Restart** for **Compositor settings**. If the problem persists,
preserve the current state and follow [troubleshooting](../troubleshooting.md).
