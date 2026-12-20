# Manage HyprShelld

[User guide](index.md) · [Installation](installation.md)

The shell runs as systemd **user** services. Use the commands below as the
logged-in desktop user, without `sudo`. Package installation/removal and the
optional machine-login setup require administrator privileges.

Starting the shell, enabling future startup, and letting Settings manage
Hyprland configuration are separate choices.

## Start for this session

From a terminal inside your Hyprland session, run:

```sh
hyprshelld-session-start
```

The command waits briefly for the Hyprland instance and the systemd user
manager to agree on the current display before starting the shell. If it
cannot verify the session, check the graphical target and the two session
values from that same terminal:

```sh
systemctl --user is-active graphical-session.target
systemctl --user show-environment | grep -E '^(WAYLAND_DISPLAY|HYPRLAND_INSTANCE_SIGNATURE)='
```

Startup applies to the current session. Saved, explicitly enabled features
can run when their services start. For a manually launched Hyprland 0.56.2
session, use a session manager such as UWSM to supply the graphical target.
Hyprland 0.57 starts its target itself. The packaged HyprShelld login companion
supplies the target for its native 0.56.2 session. Only one HyprShelld session
can use the systemd user manager at a time.

Wallpaper management starts its hyprpaper companion only when both management
and the shell are active. Do not separately enable the companion unit or an
upstream wallpaper service for the same job.

## Check status

```sh
systemctl --user status hyprshelld.service hyprshelld.target
systemctl --user --failed
```

The coordinator owns the shell session. Settings shows the systemd state of
each of its nine core services. Select the status at the bottom of the Settings
sidebar to open **Desktop services**. While the coordinator is running, you can
start, stop, or restart an individual service there. The **Bar** service
(`hyprshelld-bard.service`) owns the bars and workspace widgets on the selected displays.
**Dock** (`hyprshelld-dockd.service`) starts when **Dock → Show dock** is
enabled. You can stop it for the current session from Desktop services.
**Launcher** (`hyprshelld-launcherd.service`) owns the Full launcher, Search bar
and their shortcuts. Restarting Launcher closes its open window and keeps the
bar and search backend running. **Desktop overlays** (`hyprshelld-surfaced.service`)
handles the color picker, wallpaper transitions, lock shortcut and on-screen
volume display. A screen that is already locked has its own service.

Settings windows opened from the bar or a search result stay open when you
restart the bar or Search. Search also asks the user service manager to give
each newly launched application its own scope when the desktop reports a
process that still belongs to Search. A short-lived launcher can exit before
this happens. Applications already managed by another service stay there.

**Audio** (`hyprshelld-audiod.service`) follows volume and mute on the
default output and gain and mute on the default microphone. The
[Audio](bar.md#adjust-volume-and-choose-an-output) and
[Microphone](bar.md#adjust-microphone-gain-and-choose-an-input) widgets use it
to list and select devices independently. [Audio settings](settings.md#customize-audio-devices)
shares the same device names, visibility choices and output limits. Audio reconnects automatically
if your audio server restarts.
Stopping Audio leaves applications playing at their current levels and
disables the shell's [volume shortcuts](keyboard-shortcuts.md) and indicator.
The rest of the shell keeps running.

The optional **System Tray** service (`hyprshelld-trayd.service`) runs only
while a bar needs the [System Tray widget](bar.md#use-the-system-tray).
All displays share one host. Locking the session, hiding the bar or opening
a fullscreen window keeps the host running. Disabling the last tray widget
releases the host and removes the inactive service from **Desktop services**.
There is no need to start it manually. The configuration service keeps the
[tray preferences](bar.md#customize-the-system-tray) when the host stops.
Organization uses saved app IDs. App titles, tooltips, icons and temporary
registration tokens are excluded from those preferences.

A service that repeatedly crashes appears as failed. Its peers keep running.
Individual controls apply to the current run. The next shell start requests
the nine core services and starts the dock if **Show dock** is enabled.

To read the coordinator log, run

```sh
journalctl --user -b -u hyprshelld.service -n 80 --no-pager
```

Use [Troubleshooting](troubleshooting.md) for the appropriate service and
privacy checks before sharing a log.

## Stop the shell

To stop the coordinator and its components, run:

```sh
systemctl --user stop hyprshelld.service
```

Stopping `hyprshelld.target` also stops the group. If the coordinator process
is killed or exits unexpectedly, systemd stops the bar, enabled dock, launcher and overlays, search,
colors, configuration, component management, compositor management, and any
shell-owned wallpaper or idle companion. They stay down until you start the
shell again with `hyprshelld-session-start`.

Hyprland and ordinary applications continue running. Settings can stay open to
show the stopped desktop. Reading a page leaves stopped components alone.
Controls backed by a stopped service become available when you start it again.
Opening a first-party application that needs shell component policy can also
require the shell to be running.

Online Accounts has an independent session service. Stopping the shell does
not disconnect accounts or stop this service. To stop it as well, close Settings
and run `systemctl --user stop hyprshelld-accountsd.service`. Saved connections
remain; reopening Online Accounts can activate the service again. Reading that
page does not contact account providers.

Saved login appearance and its sharing preference survive a shell stop.
Publishing new changes resumes with the configuration service. The system
login manager, your keyring, and an already-active screen lock run independently.
See [Lock & Login](lock-login.md#choose-automatic-locking).

## Start automatically at login

After confirming manual startup, add this hook to the Lua configuration for
the Hyprland session where you want to run HyprShelld:

```lua
hl.on("hyprland.start", function()
    hl.exec_cmd("/usr/bin/hyprshelld-session-start")
end)
```

The hook runs in that Hyprland session. Systemd stops the desktop shell
services when the graphical session stops. The optional packaged **HyprShelld**
login session runs the same starter and needs no added hook. Choosing a display
manager is a separate administrator action in
[Lock & Login](lock-login.md#select-login-for-the-next-boot).

### Migrate an earlier systemd enablement

If you previously ran `systemctl --user enable hyprshelld.target`, remove the
old startup link for all graphical desktops before adding the Hyprland hook:

```sh
systemctl --user disable hyprshelld.target
```

To turn off the new automatic startup, remove the Lua hook. To stop the shell
in the current session as well, run `systemctl --user stop hyprshelld.target`.

## Update

1. Preserve your current package and back up the
   [saved configuration locations](troubleshooting.md#configuration-locations).
   Keep any pre-HyprShelld configuration backup separately.
2. Obtain the new source you intend to use. Recheck dependency compatibility,
   then follow [Build a local package](installation.md#build-a-local-package).
3. Close every Settings window and stop `hyprshelld.target` and the independent
   `hyprshelld-accountsd.service` with `systemctl --user stop`.
4. Install the exact new package with the
   [reviewed pacman transaction](installation.md#install-the-package-deliberately).
5. Run `systemctl --user daemon-reload`, then use `hyprshelld-session-start` and check status.

Keep the existing startup policy unless you intentionally want to change it.
Do not run the old processes against replaced libraries or mix files from two
installation prefixes.

If the optional `hyprshelld-login` companion is installed, update it together
with the matching base package. Package upgrades do not deliberately restart
the current login session. Keep recovery access available and test a later
boot deliberately.

Saved configuration can be upgraded when a newer service first opens it.
Installing an older binary afterward does not necessarily reverse that format
change; newer unsupported files are preserved and can become read-only.
Keep backups rather than treating a package downgrade as configuration recovery.

## Remove a package-managed installation

If HyprShelld manages `hyprland.lua`, **stop before deleting configuration**.
Uninstalling does not restore the pre-takeover entrypoint, and Settings has no
**Stop managing** action. Preserve the managed loader, generations, custom Lua,
and state. If you also want to return to a standalone configuration, arrange
that restoration from your own known-working backup separately, before
removing files needed by the next session. Do not guess from an internal
ownership record. See [takeover guidance](displays.md#before-the-first-change-take-control).

For files owned by the local Arch package:

If `hyprshelld-login` is installed, first follow its
[restoration and removal instructions](lock-login.md#remove-the-companion).
Remove the inactive companion before the base package; its dependency on the
matching base prevents accidentally removing the shell underneath it. Do not
bypass the login package's pre-transaction guard.

1. Remove the Hyprland startup hook if you added one, close Settings, and stop
   the shell:

   ```sh
   systemctl --user stop hyprshelld.target
   systemctl --user stop hyprshelld-accountsd.service
   ```

2. Check that pacman owns the installation, then remove that package:

   ```sh
   pacman -Q hyprshelld
   sudo pacman -R hyprshelld
   ```

3. Refresh the user manager:

   ```sh
   systemctl --user daemon-reload
   ```

Pacman removes package-owned files, not your HyprShelld preferences, local
component data, search index, or managed Hyprland configuration. This is not a
privacy purge. If you want to remove the stored search index, use its confirmed
**Delete stored index** action in Settings before uninstalling; the action is
not forensic erasure.

Account metadata and keyring credentials are also retained by uninstalling.
If you want them removed, use [Remove from this computer](online-accounts.md#remove-a-local-connection)
before closing Settings and uninstalling. This does not revoke the server-side
authorization; the same guide explains how to revoke it at the provider.

For a manual source installation, pacman cannot remove unowned files. Use the
manifest and backup from that exact installation. If they are missing, first
identify the paths and their ownership; do not recursively remove a prefix
such as `~/.local`, `/usr/local`, or `/usr`.

[Settings basics](settings.md) · [Troubleshooting](troubleshooting.md)
