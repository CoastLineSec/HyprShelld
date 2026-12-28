# Wallpaper

[User guide](index.md) · [Desktop](desktop.md)

Open **Settings → Appearance → Wallpaper**. Management starts off. Preview and save your choices with the shell running. Before switching it on, turn off any other app’s wallpaper feature. Rendering requires Hyprland and [hyprpaper](installation.md).

## Choose a wallpaper

1. Under **Display & image**, select **All displays · default** or [choose a display](desktop/wallpaper-displays.md).
2. Choose **Single image → Choose image…** and select a local PNG or JPEG.
3. Set **Image fit** to **Cover** to fill the screen and crop edges, **Contain** to keep the whole picture with black margins or **Tile** to repeat the image.
4. Turn on **Manage wallpapers with HyprShelld** and choose **Save & apply**. With management off, **Save preferences** keeps your selection for later.

Keep the originals in place. The shell reads them from their saved paths.

Desktop previews in Settings show the assignment for the display containing
Settings. A valid draft appears there before you save it. Discarding it brings
back the saved assignment. When management is off or the image is unavailable,
the preview uses the theme background. For folder rotation, the preview uses
the current image reported by the running shell for that folder.

## Switch images with light and dark appearance

Choose **Follow appearance**, pick a light and a dark image, select a shared fit and save. Try the [Quiet Peaks pair](desktop/wallpaper-displays.md#use-the-built-in-quiet-peaks-pair) to start.

![Wallpaper Settings with Follow appearance selected and separate light and dark image previews.](assets/guides/wallpaper-pair.png)

[Appearance schedules](appearance-automation.md) choose when the pair switches. Both files must pass validation. You can change modes without losing the inactive selections.

## Keep the background moving

<a id="service-ownership-and-turning-management-off"></a>
<a id="understand-saved-and-runtime-status"></a>

[Rotate a folder](desktop/rotation.md), [add a transition](desktop/transitions.md) or [build a palette from an image](colors.md). If a change stalls, check [image limits, runtime status and how to turn management off](desktop/wallpaper-help.md).
