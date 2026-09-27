# Manage HyprShelld

[User guide](index.md) · [Installation](installation.md)

The shell runs as systemd **user** services. Use the commands below as the
logged-in desktop user, without `sudo`. Package installation/removal and the
optional machine-login setup require administrator privileges.

Starting the shell, enabling future startup, and letting Settings manage
Hyprland configuration are separate choices.

## Start for this session

From a terminal inside your working Hyprland session, check that the graphical
session and user manager are available:

```sh
systemctl --user is-active graphical-session.target
systemctl --user show-environment | rg '^(WAYLAND_DISPLAY|HYPRLAND_INSTANCE_SIGNATURE)='
```

The target should be active, and the manager's environment should identify
your current `WAYLAND_DISPLAY` and `HYPRLAND_INSTANCE_SIGNATURE`. Do not
publish the complete environment; it may contain private values. The filter
uses `rg` from Arch's `ripgrep` package (or use `grep -E` with the same pattern).
If these values are missing or belong to an older session, correct your
session's systemd integration before starting. Do not copy another session's
values.

Then start the shell:

```sh
systemctl --user start hyprshelld.target
```

This starts the shell services and bar for the current session. It does not
enable future startup or adopt your Hyprland configuration. Saved, explicitly
enabled features can run when their services start.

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

First confirm that manual startup works and that your session starts and stops
`graphical-session.target` correctly.

```sh
systemctl --user enable hyprshelld.target
```

Enablement applies to future starts of `graphical-session.target`; it does not
start HyprShelld immediately. It is not restricted to Hyprland by a login-screen
selector. If you also use other graphical desktops, choose session-specific
startup instead of enabling it for all graphical sessions.

The optional packaged **HyprShelld** login session starts the shell explicitly;
it does not need this global user-target enablement. Choosing a display manager
is a separate administrator action in
[Lock & Login](lock-login.md#select-login-for-the-next-boot).

To disable automatic startup and stop it now:

```sh
systemctl --user disable --now hyprshelld.target
```

Disablement removes this systemd startup link. It does not remove an explicit
start command you added elsewhere, block Settings from activating a backend,
or restore Hyprland configuration.

For these command distinctions, see `man systemctl` on your system.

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
5. Run `systemctl --user daemon-reload`, then start the target and check status.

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

1. Close Settings and disable/stop automatic startup:

   ```sh
   systemctl --user disable --now hyprshelld.target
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
