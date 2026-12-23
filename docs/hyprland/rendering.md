# Rendering and scaling

[User guide](../index.md) · [Advanced](../advanced.md)

Use **Settings → System → Advanced**. Change one option and check the
affected app or screen before changing another.

## XWayland and resizing

For pixel art in an X11 app, keep **Use nearest-neighbor filtering**
enabled. Turn it off to smooth scaled text and images. A [Window Rule](../rules.md)
can still enable nearest-neighbor scaling for one app. Native Wayland
windows use a different rendering path.

`xwayland:force_zero_scaling` under **All Hyprland options → System &
Compatibility** forces scale 1. This can make X11 apps smaller on a
high-resolution display. Use [Displays](../displays.md) to change the scale
of the whole screen.

If a native Wayland app briefly shows old edges during resize, try leaving
**Extend undersized surface textures** on. Hyprland stretches the edge of
the previous image until a larger buffer arrives. The app still decides
how quickly to redraw.

## Fullscreen games

**Direct scanout** lets an eligible fullscreen surface fill an output
directly. **Disabled** keeps normal composition, **Enabled** allows eligible
surfaces and **Automatic (games only)** also requires advertised game
content. Overlays, capture, mirroring, software cursors, color management
and incompatible buffers can prevent direct scanout. Check the result
on your own display.

## Backgrounds and capture

| Control | Effect |
| --- | --- |
| Hide compositor fallback image | Use Hyprland's background color when no wallpaper covers it. |
| Hide Hyprland splash text | Hide the separate splash text. Your [wallpaper](../wallpaper.md) stays unchanged. |
| Skip workspace underlays | Skip background and bottom layers behind an active workspace. Uncovered areas can show stale pixels. Leave off for normal use. |
| Render-unfocused frame callbacks (FPS) | Control callbacks for windows using the `renderunfocused` rule while otherwise unrendered. |
| Prefer 8-bit screen capture | Request an 8-bit format for supported 10-bit outputs on a **new** share. Restart the share to compare. |
| SDR work-buffer transfer | Choose display transfer or linear processing for SDR in the internal FP16 or ICC buffer. HDR and ICC output settings stay separate. |
| Hide clean-divisor scale warning | Suppress the warning only. Check the actual scale under Displays. |

For a permission prompt during sharing, see [Hyprland permissions](../permissions.md).
