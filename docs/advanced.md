# Advanced compositor settings

[User guide](index.md) · [Hyprland](hyprland.md)

Open **Settings → System → Advanced** when you can identify a particular
rendering, compatibility or lock-screen problem. Start with one change.
Write down the old value, choose **Save & apply** and try the same task
again. Only [Displays](displays.md) has a timed layout rollback.

## Find the relevant control

| Symptom | Check |
| --- | --- |
| An older X11 app looks pixelated | [XWayland filtering](hyprland/rendering.md#xwayland-and-resizing) |
| The edges of a native app smear during resize | [Surface textures](hyprland/rendering.md#xwayland-and-resizing) |
| A fullscreen game still uses normal composition | [Direct scanout](hyprland/rendering.md#fullscreen-games) |
| Wallpaper disappears or a shared screen has the wrong colors | [Backgrounds and capture](hyprland/rendering.md#backgrounds-and-capture) |
| Desktop content shows through a lock screen | [Lock composition](hyprland/lock-and-capture.md#lock-screen-privacy) |
| A capture client misses modifier keys | [Input capture](hyprland/lock-and-capture.md#input-capture) |

Use **All Hyprland options → System & Compatibility** for additional
rendering options, diagnostics, workarounds and experimental features.

## Preserved compatibility values

Some older keys still appear for compatibility. On 0.56.2,
`misc:animate_manual_resizes` and `misc:animate_mouse_windowdragging`
have little or no visible effect. On 0.57.2 use
`layers:layers_hog_keyboard_focus` in place of its `misc` predecessor.
[Other changes in 0.57.2](hyprland/options.md#after-an-upgrade)

## Undo an experiment

**Discard draft** returns to the saved settings. **Reset to defaults**
prepares defaults for the entire Advanced page. To undo just one saved
change, put back its previous value and save again.

If the sidebar says **Review**, another edit arrived. **Load current
settings** replaces your draft. If activation failed after saving, try
**Retry apply**. Read the [recovery warning](hyprland.md#when-editing-is-unavailable)
before restoring a whole compositor configuration.
