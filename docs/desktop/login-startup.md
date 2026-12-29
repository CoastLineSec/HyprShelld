# Change the login screen at startup

[User guide](../index.md) · [Lock & Login](../lock-login.md)

Open **Settings → Privacy & security → Lock & Login** with the [login companion](login-design.md) installed.

## Select login for the next boot

In **Login at startup**, select **Use at next boot…**, review the confirmation,
then authorize it as an administrator. HyprShelld preserves the exact previous
display-manager selection, including an absent selection. Its greetd
configuration is separate from `/etc/greetd/config.toml`, which is not overwritten.

This changes the next-boot selection only. It does not stop or restart the
running login manager, log you out, reboot, or establish that HyprShelld login
is currently running. Appearance sharing alone never selects a display manager.
Keep a working administrator recovery console available before deliberately
testing a new login setup.

**Restore previous login…** restores the saved selection without interrupting
the current session. If the previous selection was absent, restoration leaves
no display manager selected. Restoration refuses to overwrite an unrelated
administrator change. A conflict is shown instead. An unavailable service means
Settings cannot inspect the selection. Check again when the service returns.

## Sign in and return safely

The packaged login uses greetd and the system's existing authentication policy.
Passwords remain within the native greeter and authentication conversation.
The shell and Settings do not handle them. Select the packaged **HyprShelld**
session for the supported graphical handoff. Startup diagnostics go to the
journal. A failed desktop
launch returns to graphical login. Its startup-status message can explain a
known failure or an unconfirmed start. If that separate status check is
unavailable or times out, login remains usable without the message. An absent
message is not proof that the desktop started successfully.

If the greeter compositor crashes, greetd gets a chance to bring back
the login screen. If a fourth start is needed within two minutes,
`hyprshelld-login-console.service` checks that tty1 is free and hands it
to the system's `getty@tty1.service`. A running login manager keeps its
terminal. If tty1 has no login prompt, for example because its getty is
masked, press **Ctrl+Alt+F2** for a text login.

Sign in with your usual local account and check
`journalctl -b -u hyprshelld-login.service`. If a shared library is missing,
[rebuild the matching packages](../setup/packages.md#update). The fallback
leaves your display manager selection unchanged. After the repair, sign
out of the recovery console. From a different terminal, an administrator
can clear the failed-start limit and retry without rebooting. First check
that no other login manager is using tty1. Starting the login manager ends
any text login there.

```sh
sudo systemctl reset-failed hyprshelld-login.service
sudo systemctl start hyprshelld-login.service
```

## Start with a fresh configuration

The desktop session keeps an existing `~/.config/hypr/hyprland.lua` and its
relative includes. On an account without that file, HyprShelld creates a
private starter configuration there. Displays use automatic placement.
Press **Super+Space** to search for Settings. Use **Super+arrow** to focus
a window, **Super+1–9** to switch workspaces and **Super+Q** to ask a window
to close, giving the application a chance to save changes.

On upgrade, HyprShelld refreshes the old **Super+Q** default in a current
managed configuration. Saved shortcut overrides take precedence. If the
private starter is still an exact copy of the previous version, login keeps
the original beside it as `.hyprland.lua.before-graceful-close` and updates
the binding. To restore that exact starter, move the backup over
`hyprland.lua` and keep the adjacent `.hyprland.lua.graceful-close-done`
marker. In an edited personal Lua configuration, check your own
**Super+Q** binding. Use `hl.dsp.window.close()` for a normal close.

To let Settings manage Hyprland, review [Take control](../displays.md#before-the-first-change-take-control)
in **Displays**. The starter stays editable until you choose that option.
If your configuration directory is read-only, login can use the packaged
starter for that session. Settings needs a writable personal configuration
and a session launched from that path before it can take control.

Check your custom startup commands for anything that could start a second shell.
They remain in effect. Arbitrary custom programs that write directly to a VT,
other desktop sessions, firmware output and administrator recovery consoles
are outside the supported text-free handoff. A shell already started by custom
configuration may have no first-frame advisory. That is not reported as a
confirmed desktop frame.

## Remove the companion

Restore the previous login selection first. Do not remove the companion while
its login service is active. Boot into the restored login setup or use an
administrator recovery session after deliberately stopping the old session.
The Arch package has a pre-transaction guard that refuses removal when the
login service is active, its state is unknown, or restoration cannot be safely
completed. It never stops the running login manager for you. Keep the guard in place so the machine always points to an installed greeter.

## Native limits and troubleshooting

Configure display resolution and scale before opening lock or login. Each native
screen keeps its prepared layout for that instance. Changing scale while it is
already displayed does not regenerate the saved arrangement.

Stock Hyprlock may expand its input field for unusually long PAM prompts.
Unusual authentication modules, multi-factor prompts, screen readers, on-screen
keyboards and uncommon display sizes require native testing. The Settings
preview cannot qualify them. A newly attached output uses an opaque emergency
authentication layout. Do not change PAM to work around a visual issue without
understanding the authentication implications.

If locking reports an unavailable service, verify the installed package and
graphical user-session environment. If another locker owns the session, use that
locker to unlock normally. For general diagnostics, see
[Troubleshooting](../troubleshooting.md) and [Manage HyprShelld](../managing.md).
