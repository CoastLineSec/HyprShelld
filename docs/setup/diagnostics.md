# Fix missing prompts, screen sharing and sound

[User guide](../index.md) · [Troubleshooting](../troubleshooting.md)

## An authentication prompt is missing

Open [Settings → Privacy & security → Authentication](../desktop/portals.md#check-graphical-authentication).
If several agents are detected, check your session startup and other logins
before choosing one. Avoid launching an extra agent to test a running one.
For a missing or failed Hyprland agent, inspect the user services with
`systemctl --user status hyprshelld-auth-agent.service hyprpolkitagent.service`.
The first is a one-time check and normally exits after startup. The second
handles prompts. A masked service may reflect a deliberate choice.

For a missing helper, check `systemctl status polkit-agent-helper.socket`
and the distribution's Polkit package. If the password visibility icon is
a square, the optional Arch package `otf-font-awesome` provides the glyph.
If the agent started before the theme file was created, check its colors
again at the next login. See [Hyprland dialogs](../appearance.md#hyprland-dialogs).

## Screen sharing or capture is unavailable

Open [Settings → Network & sharing → Screen sharing](../desktop/portals.md#check-screen-sharing-and-capture)
in an unlocked Hyprland session. Select **Refresh** after correcting a problem.

- **Desktop portal disconnected.** Check that `xdg-desktop-portal` is installed.
  If startup warns about `XDG_CURRENT_DESKTOP`, verify that your session
  launcher publishes Hyprland to the systemd user environment. A custom desktop
  list can be intentional. The warning does not block shell startup.
- **Sharing fails.** Check the Hyprland portal, PipeWire and your PipeWire
  session manager. Test with a window containing no sensitive information.
- **Capture fails.** Check for `grim` and `slurp` in the session. The test
  requires interactive screenshot support and both helpers. If a region picker
  stays open, press Escape to dismiss it.
- **Missing permission or file dialog.** Check the GTK fallback or your chosen
  provider for those requests. Existing
  [portal preferences](https://flatpak.github.io/xdg-desktop-portal/docs/portals.conf.html)
  can override Hyprland’s defaults.

The following commands only inspect the current session.

```sh
systemctl --user status xdg-desktop-portal.service xdg-desktop-portal-hyprland.service pipewire.service
systemctl --user show-environment | grep '^XDG_CURRENT_DESKTOP='
command -v grim slurp hyprland-share-picker
```

Portals start on demand. If you changed session startup or portal selection,
save your work and sign in again. Restarting portals during a call can
interrupt sharing.

## The camera light is on but the indicator is idle

A browser or calling app can use Linux’s Video4Linux2 (V4L2) interface directly,
bypassing PipeWire. Try [Check USB cameras](../desktop/portals.md#check-usb-cameras)
on the bar where you want the warning. It detects compatible USB video inputs.
Some cameras, including those using bulk transfers, provide no usable signal.

1. Check the browser's camera indicator and any open call or camera previews.
   Stop video in the app or close the tab using the camera.
2. If the light stays on, close other camera apps one at a time. An idle icon
   alone cannot confirm the camera is off.
3. If you need immediate privacy, close the physical shutter or unplug the
   external camera.

Running the shell as root or adding yourself to the video group will not make
a direct V4L2 stream appear in PipeWire.

## Volume keys or the volume indicator do nothing

1. Check **Desktop services** in Settings. **Audio** and **Desktop overlays**
   must both be running.
2. Check the server name and device list in **Settings → Displays & sound → Audio**. A hidden
   output can still be playing. Restore it under **Hidden** or turn on
   **Show virtual devices** for a bridge. Run `pactl get-default-sink` as the
   desktop user. If it fails, check
   your audio server and output selection. PipeWire users need the
   `pipewire-pulse` compatibility service. Audio can be running while it
   waits for an output.
3. Change the level in your mixer. If the indicator appears on the focused
   screen, check your [volume key assignments](../keyboard-shortcuts.md).
   The shell leaves existing key assignments alone.
