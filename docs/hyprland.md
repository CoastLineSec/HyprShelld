# Configure Hyprland

[User guide](index.md) · [Settings](settings.md)

Want a second screen on the left, a different keyboard layout or a browser
that always opens on workspace 2? Start with a task below. If you already
know a Hyprland option name, press **Ctrl+F** in Settings outside a text
field and type the name.

## Before managing your configuration

You can inspect connected displays without changing your configuration.
To save compositor changes, first read [Take control](displays.md#before-the-first-change-take-control).
**This replaces the active Hyprland configuration file without importing
your old settings.** Back up your files first. You can customize the shell's
own [bar](bar.md) and [launcher](launcher.md) independently.

## Choose a page

| I want to… | Guide |
| --- | --- |
| Arrange, mirror or scale screens | [Displays](displays.md) |
| Change a layout, touchpad, tablet or gesture | [Input](input.md) |
| Bind a key or create a submap | [Shortcuts](keyboard-shortcuts.md) |
| Change tiling, focus or groups | [Windows & Layout](windows-layout.md) |
| Assign a workspace to a display | [Workspaces](workspaces.md) |
| Place an app or style an overlay | [Rules](rules.md) |
| Adjust borders, transparency or animations | [Appearance](appearance.md) |
| Troubleshoot scaling, rendering or capture | [Advanced](advanced.md) |
| Set startup variables or review access | [Environment](environment.md) · [Permissions](permissions.md) |
| Maintain my own overrides | [Custom Lua](custom-lua.md) |

## Find and edit an option

Choose **All Hyprland options** at the bottom of the sidebar. Select a
category and filter by name, module or **Changed**. **Save Category** includes
edits hidden by your current filter. [Using the option catalog](hyprland/options.md)

## Know when a change takes effect

A reload can apply some settings immediately. Shortcuts, device profiles,
environment variables and permission rules need a new session. Check the
status after saving, then sign out and back in when ready. A display test
requires all pending changes to be active first. If the compositor exits,
Settings shows next-login changes as staged until the replacement session
confirms loading them.

## Compositor compatibility

HyprShelld supports discovery and managed Lua reloads on Hyprland **0.56**
and the unmodified **0.57.2** release. Each uses its own option catalog.

If Settings identifies safe mode, sign out and back in when ready. If a
configuration option or folder prevents verification, start Hyprland without
that override. When the running build cannot open settings verified for
0.57.2, use the unmodified release. The service retries automatically.

[Check the session and review an upgrade](hyprland/options.md#check-the-session)

## When editing is unavailable

Follow the banner before making another change. **Retry apply** uses the
saved settings. **Restore last working configuration** can replace pending
changes across *all* compositor pages. [Recovery messages](displays.md#status-and-recovery-messages)
