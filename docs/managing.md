# Manage HyprShelld

[User guide](index.md) · [Install](installation.md) · [Update or remove](setup/packages.md)

Run shell commands as your desktop user. You can try one session, start at
login or [let Settings manage Hyprland](getting-started.md#before-managing-hyprland).
Each is a separate choice.

## Start for this session

From a terminal inside Hyprland, run

```sh
hyprshelld-session-start
```

The starter checks that the systemd user manager has the right display.
Only one HyprShelld session can use that manager at a time.
[If startup fails](troubleshooting.md#services-do-not-reach-a-ready-state)

## Check status

Open **Settings → System → Desktop services**. Use **Restart** on a failed
service to leave the others running. Restarting Launcher, for example, closes
its window and leaves the bar running. Controls apply to the current session.
For a terminal check, run

```sh
systemctl --user status hyprshelld.service hyprshelld.target
systemctl --user --failed
```

[Find a service and check its log](setup/services.md)

## Stop the shell

```sh
systemctl --user stop hyprshelld.service
```

The coordinator and its shell components stop together. Hyprland, Settings
and ordinary applications can stay open. An active screen lock, your keyring
and the login manager are independent.

If the coordinator crashes, systemd retries after one second while the other
shell components keep running. Five starts are allowed in 60 seconds. If a
further start is refused, the shell group stops. Once the cause is resolved,
wait 60 seconds and run `systemctl --user start hyprshelld.service`.
A deliberate stop never schedules a restart.

Background mail, contacts and [offline file checks](setup/packages.md#stop-before-changing-packages) can continue.
Online Accounts also runs separately. To stop it, close Settings and run
`systemctl --user stop hyprshelld-accountsd.service`. This keeps your saved
connections. Opening Online Accounts can start it again.

## Start automatically at login

Try a manual start first. The packaged **HyprShelld** login session already
runs the starter. For a Hyprland session you manage yourself, add this once
to the Lua file you own. In a managed configuration, use
[Custom Lua](custom-lua.md) for personal additions.

```lua
hl.on("hyprland.start", function()
    hl.exec_cmd("/usr/bin/hyprshelld-session-start")
end)
```

Remove the hook to turn off this startup method. To change the machine's
login screen, use [Lock & Login](desktop/login-startup.md).

### Migrate an earlier systemd enablement

If you previously enabled `hyprshelld.target` for every graphical session,
run `systemctl --user disable hyprshelld.target` before adding the hook.

## Update

[Back up and update both packages](setup/packages.md#update) together if you
use the optional login screen.

## Remove a package-managed installation

[Restore login and check your Hyprland configuration first](setup/packages.md#remove-a-package-managed-installation).
Package removal keeps user data and won't undo takeover.
