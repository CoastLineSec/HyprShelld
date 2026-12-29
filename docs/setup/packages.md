# Update or remove HyprShelld

[User guide](../index.md) · [Installation](../installation.md) · [Manage the shell](../managing.md)

These instructions cover the Arch packages. For a manual install, use its
original manifest and backups. Never remove an entire installation prefix.

## Update

1. Save your old packages and [back up preferences and managed files](../troubleshooting.md#configuration-locations).
   Keep the original Hyprland configuration separately. A package downgrade
   can't reliably undo a settings format change.
2. Check dependency versions and [build the new packages](../installation.md#build-a-local-package).
3. Close Settings and [stop the shell and app services](#stop-before-changing-packages).
4. [Install the exact new archive](../installation.md#install-the-package-deliberately).
   If you use `hyprshelld-login`, pass both matching archive paths to the
   same `pacman -U` command. Keep administrator recovery access available.
5. After `systemctl --user daemon-reload`, [start the shell and check status](../managing.md).
   If the Files timer was active, resume it with
   `systemctl --user start hyprshelld-filesd.timer`.

Both packages check every directly linked shared library. Where Arch exposes a
versioned library dependency, the package records that ABI. Email and Calendar
require libical 4.0.x because the library filenames include the minor version.
Rebuild with updated dependency bounds before moving to 4.1. Other libraries,
including Qt, depend on their provider packages and may still require a
rebuild after an update. If pacman reports a library dependency conflict, rebuild
against the target versions in a matching Arch build environment and include
the matching packages in the upgrade. Keep dependency checks enabled.

## Remove a package-managed installation

**Before uninstalling**, make sure you can sign in and start Hyprland
without the packages.

1. If you selected the login companion at startup, [restore the previous
   selection](../desktop/login-startup.md#remove-the-companion) and boot into it.
   Remove an installed companion before the base package, even if you never
   enabled it. Keep the package guard in place.
2. If Settings manages `hyprland.lua`, [review the managed files](../displays.md#configuration-locations).
   Preserve the loader, generated files, custom Lua and state. To return to
   your old setup, restore your own known-working configuration separately.
   Uninstalling won't bring it back.
3. Remove any startup hook you added. To remove account credentials or the
   local index, use [Remove from this computer](../accounts/manage.md#remove-a-local-connection)
   or **Delete stored index** in [Search settings](../desktop/search-index.md)
   while the services are available.
4. Close Settings and [stop the shell and app services](#stop-before-changing-packages).
   Verify package ownership and review the removal transaction.

```sh
pacman -Q hyprshelld
sudo pacman -R hyprshelld
systemctl --user daemon-reload
```

Pacman keeps your personal configuration, app data, search index and saved
connections. It doesn't revoke provider access.

## Stop before changing packages

Wait for transfers, mail and sync to finish. Check that Secret Folder is
locked, then save your work and close all HyprShelld apps. The app workers and the
Files timer can run independently. Note whether the timer was active so
you can resume it after updating.

```sh
systemctl --user is-active hyprshelld-filesd.timer
systemctl --user stop hyprshelld-filesd.timer hyprshelld.target
systemctl --user stop hyprshelld-emaild.service hyprshelld-contactsd.service hyprshelld-filesd.service
systemctl --user stop hyprshelld-accountsd.service
```
