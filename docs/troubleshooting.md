# Troubleshooting

[User guide](index.md) · [Check status](managing.md#check-status) · [Back up settings](setup/recovery.md#configuration-locations)

## Installation and startup

### The command or user unit cannot be found

Check the [installed package and unit paths](installation.md#check-for-an-existing-installation).
Building a package leaves it uninstalled. After installing, run
`systemctl --user daemon-reload`. Check where a mask came from before
changing it.

### Services do not reach a ready state

Run these in a terminal **inside the affected Hyprland session**.

```sh
systemctl --user is-active graphical-session.target
systemctl --user show-environment | grep -E '^(WAYLAND_DISPLAY|HYPRLAND_INSTANCE_SIGNATURE)='
```

The graphical target should be active and both values should match this
session. Check your session launcher if they don't. Only one HyprShelld
session can run per user manager. [Try starting again](managing.md#start-for-this-session).

### The bar works but Super+Space does not

Click **Launcher**. If it opens, check the [shortcut](launcher.md#managed-shortcut).
Starting the shell doesn't add bindings to your own Hyprland configuration.

### Settings opens after the shell was stopped

Settings runs independently. Use `hyprshelld-session-start` to bring back
the services it controls.

## Desktop health and recovery

Click the status in the Settings sidebar. If a single service fails, choose
**Restart** beside it and wait until it shows as running. If the status is
unavailable, [check the service log](setup/services.md).

<a name="an-authentication-prompt-is-missing"></a>
<a name="screen-sharing-or-capture-is-unavailable"></a>
<a name="volume-keys-or-the-volume-indicator-do-nothing"></a>
<a name="searchd-or-colors-fails-but-restart-is-unavailable"></a>

- [No authentication prompt](setup/diagnostics.md#an-authentication-prompt-is-missing)
- [Screen sharing or capture fails](setup/diagnostics.md#screen-sharing-or-capture-is-unavailable)
- [Camera light on with an idle indicator](setup/diagnostics.md#the-camera-light-is-on-but-the-indicator-is-idle)
- [Volume keys do nothing](setup/diagnostics.md#volume-keys-or-the-volume-indicator-do-nothing)
- [Restart is unavailable](setup/services.md#restart-is-unavailable)
- [A widget is in safe mode](components.md#if-a-component-cannot-run)

## When settings cannot be saved

Check the warning on the affected page. Keep a draft if another app
changed a setting. [Resolve a conflict or read-only file](setup/recovery.md#when-settings-cannot-be-saved).

## Configuration recovery messages

[Check what recovered](setup/recovery.md#configuration-recovery-messages)
before restoring anything. A compositor restore affects all managed pages.

## Configuration locations

[Find your preferences, recovery copies and Lua files](setup/recovery.md#configuration-locations).
Preserve both the active file and its backup.

## Feature-specific help

[Search](desktop/search-index.md) · [Wallpaper](desktop/wallpaper-help.md) ·
[Night Light](desktop/night-light-help.md) · [Displays](displays.md) ·
[Online Accounts](accounts/manage.md)

## Before reporting a problem

Include the package version or commit, the steps, the exact message and
what you expected. Redact personal paths, names, account details and private
window contents. Leave out credentials, full configurations, search databases
and environment dumps.
