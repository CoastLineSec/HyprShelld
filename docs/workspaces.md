# Workspaces

[User guide](index.md) · [Hyprland](hyprland.md)

With the default [shortcuts](keyboard-shortcuts.md), press **Super+3**
to switch to workspace 3. Add **Shift** to send the focused window there.
To change how workspace names or icons appear, edit the [bar](bar.md).

In **Settings → Windows & workspaces → Workspaces**, use **Behavior** for
switching and **Workspace Rules** for individual workspaces.

[Keep a workspace on one display](hyprland/workspace-rules.md) · [Open an app on a workspace](rules.md#place-an-application-on-a-workspace)

## Switch back quickly

Enable **Switch back from the current workspace**. Pressing the shortcut
for the workspace you're already on returns you to the previous one.
Enable **Keep workspace cycle history** to keep cycling through recent
workspaces.

A special workspace is a temporary overlay you can toggle with a shortcut.
It closes when empty by default. Choose **Hide special workspace after a
change** if you also want it to disappear when you switch workspaces.

## Choose where focus lands

- For changes between displays, choose **Cross-output pointer target**.
  The default is **Last active window**. You can also pick **Workspace center**.
- Under **Pointer placement**, configure ordinary changes and special
  workspaces separately. **Enabled** targets the last-focused window.
  **Force** bypasses ordinary [pointer jump suppression](hyprland/pointer.md).
  Empty workspaces have no window to target.
- If an app launches slowly, **Track launch workspace → First window** keeps
  its initial window on the launching workspace for up to 10 seconds by
  default. **Window and children** extends tracking to child processes
  without using that timeout.

## Tune workspace swipes

First [bind a touchpad swipe](hyprland/gestures.md). Start with the default
300-pixel distance and 0.5 completion threshold. If a quick, short swipe
still switches workspaces, set **Force-change speed** to 0. To avoid
creating another workspace accidentally, disable **Create a workspace at
the end**. **Touchscreen edge swipe** has its own switch and requires no
touchpad binding.

**Save & apply** saves both tabs. **Discard draft** cancels unsaved changes
on both. **Reset to defaults** clears your entire workspace rule list when
saved. [Check apply status](displays.md#status-and-recovery-messages)
