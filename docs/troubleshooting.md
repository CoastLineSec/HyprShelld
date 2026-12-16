# Troubleshooting and FAQ

[User guide](index.md) · [Manage HyprShelld](managing.md)

Start with the message in Settings. Preserve the affected configuration before
editing or deleting files; a recovery copy may be the only remaining copy of
your choices.

## Installation and startup

### The command or user unit cannot be found

Confirm that you installed the package, not only built it. Follow
[Installation](installation.md), then refresh systemd with
`systemctl --user daemon-reload`. Use `type -a hyprshelld-settings` and
`systemctl --user show hyprshelld-configd.service -p FragmentPath` to check
whether a manual installation or user unit is shadowing the expected files.

If a unit is masked, inspect where the mask came from before changing it; it
may be an intentional way of keeping a previous installation inactive.

### Services do not reach a ready state

Start from a terminal inside the intended Hyprland session, with a working user
manager and the correct session environment. See
[Start for this session](managing.md#start-for-this-session).
Do not use a root shell or start a second Hyprland instance to fix this.

### The bar works but Super+Space does not

The binding must exist in the active Hyprland configuration. An unmanaged
session does not receive it merely because HyprShelld starts. Use the bar
Launcher button or **Searchd → Experience → Open Full launcher / Open Search
bar**, and see [managed shortcuts](launcher.md#managed-shortcut).

### Settings opens after the shell was stopped

Settings runs independently. A stopped shell stays stopped when you open its
status or preferences. Run `hyprshelld-session-start` from your Hyprland session
to restore shell services. See [Stop the shell](managing.md#stop-the-shell).

## Desktop health and recovery

The sidebar distinguishes **Desktop ready**, a failed-component count,
**Desktop services stopped**, **Health service unavailable**, and **Status
unavailable**. An unavailable status is not an all-clear.

When a service fails persistently, use **Restart** beside that affected part
if the action is available. This includes Searchd and Colors, even when more
than one service has failed. **Restarting…** means the request is being submitted.
The warning stays until the service is confirmed running; accepting a request
is not recovery.
This does not restart Hyprland.

If the health service is unavailable, Settings can read systemd state directly,
but this fallback cannot request recovery. Wait for reconnection or inspect
the relevant service log:

```sh
journalctl --user -b -u hyprshelld-configd.service -n 80 --no-pager
```

Use the unit matching the failing part: `hyprshelld.service` for coordination,
`hyprshelld-configd.service` for shell preferences,
`hyprshelld-componentd.service` for installed components,
`hyprshelld-compositord.service` for managed Hyprland configuration,
`hyprshelld-searchd.service` for search, `hyprshelld-colord.service` for
colors, `hyprshelld-bard.service` for the bar and workspace widgets,
`hyprshelld-dockd.service` for the optional dock,
`hyprshelld-audiod.service` for speaker volume, microphone gain, mute and device selection,
`hyprshelld-trayd.service` for the [on-demand tray host](managing.md),
`hyprshelld-launcherd.service` for the launcher windows and their shortcuts,
or `hyprshelld-surfaced.service` for the picker, wallpaper transitions,
volume indicator and lock shortcut.

For a single third-party widget's **Try Again** or safe-mode message, use the
[Components guide](components.md#if-a-component-cannot-run), not a repeated
whole-shell restart.

### An authentication prompt is missing

Open [Settings → Authentication](settings.md#check-graphical-authentication).
If several agents are detected, check your session startup and other logins
before choosing one. Avoid launching an extra agent to test a running one.
For a missing or failed Hyprland agent, inspect the user services with
`systemctl --user status hyprshelld-auth-agent.service hyprpolkitagent.service`.
The first is a one-time check and normally exits after startup. The second
handles prompts. A masked service may reflect a deliberate choice.

For a missing helper, check `systemctl status polkit-agent-helper.socket`
and the distribution's Polkit package. If the password visibility icon is
a square, the optional Arch package `otf-font-awesome` provides the glyph.
For stale colors after first enabling synchronization, open a new dialog or
try your next login. See [Match Hyprland dialogs](appearance.md#match-hyprland-dialogs).

### Screen sharing or capture is unavailable

Open [Settings → Screen sharing](settings.md#check-screen-sharing-and-capture)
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
- **No permission or file dialog.** Check the GTK fallback or your chosen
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

### Volume keys or the volume indicator do nothing

1. Check **Desktop services** in Settings. **Audio** and **Desktop overlays**
   must both be running.
2. Check the server name and device list in **Settings → Audio**. A hidden
   output can still be playing. Restore it under **Hidden** or turn on
   **Show virtual devices** for a bridge. Run `pactl get-default-sink` as the
   desktop user. If it fails, check
   your audio server and output selection. PipeWire users need the
   `pipewire-pulse` compatibility service. Audio can be running while it
   waits for an output.
3. Change the level in your mixer. If the indicator appears on the focused
   screen, check your [volume key assignments](keyboard-shortcuts.md).
   The shell leaves existing key assignments alone.

### Searchd or Colors fails but Restart is unavailable

Searchd and Colors have their own **Restart** actions when the health service
is connected. If that service is unavailable, Settings instead shows read-only
systemd status. You can use the terminal while recovery controls are unavailable.

If the whole shell is stopped, run `hyprshelld-session-start` from your Hyprland
session. If the coordinator is already running, inspect the affected service's
log. After addressing the cause, you can retry Searchd individually:

```sh
systemctl --user reset-failed hyprshelld-searchd.service
systemctl --user restart hyprshelld-searchd.service
systemctl --user status hyprshelld-searchd.service
```

For Colors, replace `hyprshelld-searchd.service` with
`hyprshelld-colord.service` in all three commands. These commands clear that
service's failure/start-limit counters and start it again; they do not reset
preferences or restart Hyprland. Previously enabled indexing resumes when
Searchd starts. If the service fails again, preserve the new log and seek help
instead of repeatedly clearing the failure. See `man systemctl` for command
details.

## When settings cannot be saved

Check the reason before retrying:

- **Invalid draft:** correct the marked field or discard that draft.
- **Changed elsewhere / Review:** your local draft is retained. Load current
  settings explicitly before continuing; do not overwrite the saved JSON.
- **Feature disabled:** re-enable the built-in feature in Components.
- **Service unavailable:** leave Settings open for reconnection; displayed
  values may be the last values it could read.
- **Read-only or newer format:** the file is preserved, not overwritten.
  Use a compatible service version and keep the existing copies.

Core preferences and component preferences have separate recovery copies.
A **Bar settings** warning can disable height, shared-spacing, and border
controls. A workspace-settings warning can affect only the **Workspaces** card,
for example when the component catalog or placement cannot be read. A complete
configuration-service outage can affect both. This differs from intentionally
turning the switcher off.

A retained preview is not evidence that saving is available. Each area refreshes
and re-enables its controls when its own service and state become usable.

## Configuration recovery messages

**Restored from the last known good copy** means the named area's active file
was missing or damaged and a valid recovery copy was used. Review the recovered
choices.

**Safe defaults are in use** means neither copy of that area was usable and
defaults were written. Other independently stored areas are not reset by that
message.

If either message keeps returning, preserve both the active and recovery files
before seeking help. Do not delete either as a first step. A newer unsupported
recovery file can also leave readable active choices read-only.

Managed Hyprland recovery is separate. **Retry apply** retries the exact saved
configuration; some changes can reload now while others are staged for the next
sign-in. A staged configuration is not wholly active just because revision
numbers match. Once it is staged, the retry action may disappear until another
preparation is needed.

**Restore last working configuration** asks for confirmation before replacing
pending settings across the compositor. It does not limit restoration to the
current page, undo takeover, or recover shell color/Favorites preferences.
Read [Appearance recovery](appearance.md#restore-the-last-working-configuration)
and [display recovery](displays.md#status-and-recovery-messages) first.

## Configuration locations

These are the default locations. If you set `XDG_CONFIG_HOME`,
`XDG_STATE_HOME`, `XDG_DATA_HOME`, or `XDG_CACHE_HOME`, the corresponding paths move beneath
those directories.

| What is stored | Default location |
| --- | --- |
| Shell preferences | `~/.config/hyprshelld/settings.json` |
| Shell preference recovery copy | `~/.local/state/hyprshelld/settings.last-good.json` |
| Component preferences and placements | `~/.config/hyprshelld/components.json` |
| Component preference recovery copy | `~/.local/state/hyprshelld/components.last-good.json` |
| Installed local component packages | `~/.local/share/hyprshelld/components/` |
| Component catalog transaction state | `~/.local/state/hyprshelld/componentd/` |
| Derived local search index | `~/.cache/hyprshelld/searchd/filesystem.sqlite3` |
| Managed Hyprland desired state | `~/.local/state/hyprshelld/compositor/desired.json` |
| Last working managed Hyprland state | `~/.local/state/hyprshelld/compositor/last-good.json` |
| Managed entrypoint | `~/.config/hypr/hyprland.lua` |
| User-owned custom Lua, loaded last | `~/.config/hypr/user-custom.lua` |
| Generated Lua, ownership data, private original and activation records | `~/.config/hypr/hyprshelld/` |

Ordinary Settings changes preserve `user-custom.lua`. The other files are
service-owned state or generated output, not a second Settings interface.
Keep related managed configuration and state together in a backup. The
pre-takeover original and the last working managed state serve different
purposes; see [Displays](displays.md#configuration-locations).

Keep local component package data with component preferences when backing up
third-party widgets. The search index is derived data and is not needed to
restore preferences; use Searchd's rebuild controls to recreate it. It may
contain private extracted material, so do not include it in a public report.

## Feature-specific help

- [Searchd](launcher.md#availability-and-privacy): providers, permissions,
  indexing and typed actions.
- [Colors](colors.md): palette generation, missing images, and color sampling.
- [Wallpaper](wallpaper.md#understand-saved-and-runtime-status): saved versus
  active images, disabled management, renderer conflicts, and retry.
- [Appearance schedules and Night Light](appearance-automation.md): location
  permission, fixed/solar schedules, and hyprsunset ownership.
- [Displays](displays.md): Test/Keep/Revert and configuration conflicts.

## Before reporting a problem

Include the source commit or package version, dependency versions, affected
Settings page, exact visible error, and a short description of what you did
and expected. Identify whether the problem appears while saving, applying,
or signing in.

Review logs and screenshots before sharing. Remove usernames, home paths,
private filenames, window titles, environment values, and unrelated desktop
content. Do not publish complete configuration, an index database, or the
user manager's environment as routine diagnostics.
