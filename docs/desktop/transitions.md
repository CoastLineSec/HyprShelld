# Animate wallpaper changes

[User guide](../index.md) · [Wallpaper](../wallpaper.md)

1. Choose how images change under **Wallpaper transitions → Effect**.

   - **None** switches immediately.
   - **Crossfade** blends between images. This is the default.
   - **Slide** pushes the old image aside.
   - **Soft wipe** reveals the image along a soft edge.
   - **Zoom fade** adds a subtle zoom to the blend.
   - **Circle reveal** opens outward from the center.

2. Set **Duration** from 100–2000 milliseconds. The default is 500.
3. For Slide or Soft wipe, choose **Left**, **Right**, **Up**, or **Down**. Left is
   the default.
4. Use **Play preview** to try the effect inside Settings, then save.

![Wallpaper transitions card showing the landscape preview, Crossfade effect, 500-millisecond duration, and reset controls.](../assets/guides/wallpaper-transitions.png)

*The Settings card showing a sample transition.*

One effect applies to all displays, including saved image changes, appearance
switches, and rotation. **Play preview** uses your selected light and dark
images when both are available and different. Otherwise, it uses sample
landscapes. Playing the preview leaves the desktop and saved settings unchanged.
**Reset transitions** restores the default
effect, timing, and direction in the draft. Save to keep them. Unused timing and
direction choices are retained, and a transition-only save does not reapply an
unchanged wallpaper. Disabling animations in Appearance suppresses wallpaper
motion without erasing the chosen effect.

Animation requires the running shell and an applied managed Hyprland
configuration containing HyprShelld's wallpaper layer rules. Updating the
application alone does not change or reload your personal compositor
configuration. **Do not take control just to dismiss a transition warning.**
First read [Displays](../displays.md) for the replacement and backup consequences.
Static wallpaper remains available without those rules.

Transitions sit behind normal windows without taking keyboard focus, intercepting
input, or reserving space. Hyprpaper remains the settled renderer. At most one
display transitions at a time. Multiple displays do not change in the same frame.
Idle wallpapers do not animate continuously.

Settings reports a static fallback separately from an unsuccessful wallpaper
change. Initial images, missing or changed old images, disabled animations,
missing layer rules, an unavailable animation preference, unavailable shell
surfaces, and oversized outputs use a static change. The transition limit is
4096 pixels on either axis and 8,388,608
pixels total. Soft wipe and Circle reveal also need a supported graphics backend.
Other renderers may therefore switch immediately while keeping the chosen effect.

Custom Hyprland layer rules can override the managed ordering. The managed
`hyprpaper` animation rule remains present even with wallpaper management off,
and also matches another instance using that namespace. It does not stop that
instance. Check the result on each display. A Settings preview cannot confirm
on-screen timing, color management, or exact fit.
