# Windows & Layout

[User guide](index.md) · [Hyprland](hyprland.md)

Open **Settings → Windows & workspaces → Windows & Layout**. Start with
**Default layout** and watch the pinned preview as windows open and close.
Choose **Pause motion** to study the arrangement. The preview leaves your
actual windows in place.

## Choose the default layout

| Layout | When to try it |
| --- | --- |
| **Dwindle** (default) | Divide the available space again for each new window |
| **Master** | Keep an editor prominent with reference windows beside it |
| **Scrolling** | Work across a moving strip of columns |
| **Monocle** | Give the current tiled window the whole available area |

Choose **Save & apply**, check the status and open another window. If only
one workspace behaves differently, check its [Workspace Rule](hyprland/workspace-rules.md).
The tabs under **Layout-specific behavior** let you [tune each
layout](hyprland/layouts.md) without switching your default.

## Resize and snap

With the default [shortcuts](keyboard-shortcuts.md), press **Super+Shift+T**
to float a window. Hold **Super** and drag with the left mouse button to
move it or the right button to resize it.

- Enable **Resize from borders and gaps** for a larger grab area. Adjust
  **Border grab area** and **Show resize cursor** to taste.
- Enable **Snap floating windows** to align windows as you drag. Monitor
  and window snap distances each start at 10 layout pixels.
- Choose **Respect window gaps** to keep space between snapped windows.
  Enter **Floating-window edge gaps** in top, right, bottom, left order.

## Adjust how windows behave

[Group windows like tabs](hyprland/groups.md) · [Choose focus and hide a launching terminal](hyprland/focus.md) · [Apply a rule to one app](rules.md)

All controls on this page share one draft. **Discard draft** cancels your
unsaved edits. **Reset to defaults** only prepares a reset until you save.
If a saved setting seems to have no effect, check [custom Lua](custom-lua.md)
and [apply status](displays.md#status-and-recovery-messages).
