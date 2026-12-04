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
systemctl --user status hyprshelld.target
systemctl --user --failed
```

An active target alone does not mean every component is healthy. Settings shows
the combined desktop status and names failed parts. To see logs for a specific
core service, for example:

```sh
journalctl --user -b -u hyprshelld.service -n 80 --no-pager
```

Use [Troubleshooting](troubleshooting.md) for the appropriate service and
privacy checks before sharing a log.

## Stop the shell

Close Settings and stop the target:

```sh
systemctl --user stop hyprshelld.target
```

The bar, Searchd surfaces, and target services stop. This does not log you out
or stop Hyprland, and it does not erase preferences or restore an entrypoint
you previously let HyprShelld replace.

Settings is independent. Opening it again can start configuration, component,
compositor-settings, search, or color services even while the target remains
stopped. Previously enabled Night Light or indexing can resume with those
services; closing Settings alone does not stop them. Turn those features off
in Settings if that is your intent, or stop the target again after closing it.
Wallpaper management still requires the active shell.

Online Accounts has an independent session service. Stopping the shell does
not disconnect accounts or stop this service. To stop it as well, close Settings
and run `systemctl --user stop hyprshelld-accountsd.service`. Saved connections
remain; reopening Online Accounts can activate the service again. Reading that
page does not contact account providers.

If you enrolled automatic login-appearance sharing, configd can also publish
saved appearance changes while the shell is stopped. Manage this separately
in [Lock & Login](lock-login.md#share-a-saved-appearance). Stopping the shell
does not stop the system login manager or revoke appearance sharing.
It stops the shell's automatic idle-locking companion, but does not stop an
already-running lock screen or disable the independent manual lock command.
See [Lock & Login](lock-login.md#choose-automatic-locking) for the distinction.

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
