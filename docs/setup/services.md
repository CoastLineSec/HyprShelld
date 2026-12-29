# Find a service and read its log

[User guide](../index.md) · [Manage HyprShelld](../managing.md) · [Troubleshooting](../troubleshooting.md)

Use **Settings → System → Desktop services** to check a single component.
For details, run this in the affected user's session. Substitute the unit
from the table for `hyprshelld-bard.service`.

```sh
journalctl --user -b -u hyprshelld-bard.service -n 80 --no-pager
```

| If the problem is… | Check this unit |
| --- | --- |
| The whole shell | `hyprshelld.service` |
| Saving shell preferences | `hyprshelld-configd.service` |
| Installed widgets or apps | `hyprshelld-componentd.service` |
| Applying managed Hyprland changes | `hyprshelld-compositord.service` |
| Bar and workspace buttons | `hyprshelld-bard.service` |
| Dock | `hyprshelld-dockd.service` |
| Notifications | `hyprshelld-notificationd.service` |
| System Tray | `hyprshelld-trayd.service` |
| Launcher window or shortcuts | `hyprshelld-launcherd.service` |
| Search results or indexing | `hyprshelld-searchd.service` |
| Palette | `hyprshelld-colord.service` |
| Volume, microphone or devices | `hyprshelld-audiod.service` |
| Color picker, volume overlay or lock shortcut | `hyprshelld-surfaced.service` |
| Weather or timers | `hyprshelld-weatherd.service` or `hyprshelld-clockd.service` |
| Background mail, contacts or offline files | `hyprshelld-emaild.service`, `hyprshelld-contactsd.service` or `hyprshelld-filesd.service` |
| Connected accounts | `hyprshelld-accountsd.service` |

The dock starts when **Show dock** is enabled. All displays share a single
tray host. Removing the last tray widget releases it. A Stop in Desktop
services lasts through coordinator recovery. Starting the component,
turning its demand off and back on, or starting a fresh shell releases
that stop. New demand during recovery still starts the component.

Leave wallpaper and idle companions under shell control to avoid duplicate processes.

## Restart is unavailable

If the coordinator is stopped, [start the shell](../managing.md#start-for-this-session).
If Settings can only read systemd status, wait for the health service to
reconnect. For a service that reached its restart limit, fix the cause first.
For example, to retry Searchd once, run

```sh
systemctl --user reset-failed hyprshelld-searchd.service
systemctl --user restart hyprshelld-searchd.service
systemctl --user status hyprshelld-searchd.service
```

Previously enabled indexing resumes when Searchd starts. For Colors, use
`hyprshelld-colord.service` in the same three commands. If the failure
recurs, save the new log and [remove private information](../troubleshooting.md#before-reporting-a-problem)
before sharing it.
