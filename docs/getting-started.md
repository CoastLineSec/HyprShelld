# Your first session

[User guide](index.md) · [Installation](installation.md)

You can try the shell and keep your own Hyprland configuration.

## Before you begin

Start with a working Hyprland session on Arch Linux x86-64, a systemd user
manager and a user D-Bus session. [Check versions and install the development
package](installation.md) first. Keep a terminal open.

## If you already use another shell

Use its own controls to stop overlapping bars, shortcuts and notifications
for this session. Keep its startup files until you've tried HyprShelld.
Leave wallpaper management and Night Light off while other tools run those jobs.

## First launch

1. In your Hyprland terminal, run `hyprshelld-session-start`.
2. Run `hyprshelld-settings`. On **Home**, check the desktop status in
   the sidebar. If a service failed, [check that service](troubleshooting.md#desktop-health-and-recovery).
3. Click **Launcher** on the bar and type `Calculator`. Press **Esc** to close
   the launcher. **Super+Space** needs a [configured shortcut](launcher.md#managed-shortcut).
4. Try **Ctrl+F** in Settings outside a text field. Search for `autohide`
   and press **Enter** to visit the result.

To end the trial, [stop the shell](managing.md#stop-the-shell) and restart
your usual desktop tools. To keep it, [set up automatic startup](managing.md#start-automatically-at-login).

## Make it yours

Choose a [style](appearance.md), add a [bar widget](bar.md) or set
[a different wallpaper on each display](wallpaper.md). File indexing is off
until you [choose what to search](desktop/file-search.md) and enable it.

## Before managing Hyprland

**Take control** in Displays replaces `~/.config/hypr/hyprland.lua` with a
managed loader. It doesn't import your existing settings. Back up your files
and [read the takeover instructions](displays.md#before-the-first-change-take-control)
before confirming. Your [custom Lua](custom-lua.md) loads last and can
override a setting.

HyprShelld keeps the original for recovery. Stopping or uninstalling the
shell won't restore it. There is no **Stop managing** button.

[Desktop guide](desktop.md) · [Apps](applications.md) · [Get help](troubleshooting.md)
