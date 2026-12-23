# Troubleshoot or stop wallpaper management

[User guide](../index.md) · [Wallpaper](../wallpaper.md)

## Image and folder limits

| Selection | Supported limit |
| --- | --- |
| Image types | Static PNG and JPEG (`.png`, `.jpg`, `.jpeg` in the folder browser, case-insensitive). |
| Image size | 32 MiB, 32,000,000 pixels total, and 16,384 pixels on either axis. |
| Saved folders | 16 folders, only one selected library folder is browsed at a time. |
| Folder page | 24 thumbnails, in stable case-sensitive filename order. |
| Folder inventory | 4,096 image candidates, 20,000 total entries, and a 2 MiB listing. |

A folder that exceeds any limit is rejected in full.
Choose a smaller folder or shorter paths. Corrupt images appear as errors,
not selectable thumbnails. JPEGs with a truncated stream or data appended after
their closing image marker are rejected. Re-export an affected image as a clean
PNG or JPEG. Renaming a file extension alone leaves its contents unchanged.

Wallpaper selection does not scan your home directory, download images, use the
Searchd index, or index embedded metadata. Runtime watches track selected files
and their immediate parents. For a light/dark pair only the currently selected
member is watched. Rotation reads its explicitly chosen folder on each step.
Original images and folders are never deleted by wallpaper controls.

## Understand saved and runtime status

Saving and rendering are separate. **Wallpaper requests accepted** means
hyprpaper accepted the requests. **Reported:** shows the image path it reports,
not proof of a physically presented frame or the chosen fit. Check the image on
the display when verifying appearance. Displays update independently. One
display's error does not mean every display failed.

| What you see | What to do |
| --- | --- |
| Shell stopped | Start the shell when ready. Saved choices do not start it automatically. |
| Settings changed elsewhere | Your draft is retained. **Load current settings** discards it and loads the latest saved preferences. Then make your edits again. |
| Image unavailable or some displays need attention | Restore the file or choose a valid replacement. Save or discard edits, then use **Retry saved wallpapers** when offered. |
| Another hyprpaper instance is in control | Disable its owning wallpaper feature first. HyprShelld does not adopt or terminate that instance. |
| Wallpaper management unavailable | Check the Hyprland session, installed dependencies, and shared appearance state. Retry after correcting the cause. |
| Controls disabled after an update | Reconnect or update the installed services to match Settings. Do not erase saved preferences to work around an incompatible service. |

A failed replacement may leave the previous wallpaper visible. That image
cannot be promised after the renderer restarts if its source no longer exists.
An unavailable display override with no reported existing image can fall back
to the valid default, marked as a fallback. A paired default uses only the image
matching the current appearance.

If an entire source parent directory was moved away and restored, use
**Retry saved wallpapers** when the error offers it. Folder browsing has its own
**Refresh** action. Refreshing thumbnails does not retry desktop rendering.
For service and configuration recovery, see [Troubleshooting](../troubleshooting.md).

## Service ownership and turning management off

Turn off **Manage wallpapers with HyprShelld** and save to stop only
HyprShelld's owned hyprpaper companion. Your image, folder, rotation, and
transition choices are retained. This does not restore another wallpaper
application or guarantee that the last image remains visible.

HyprShelld does not edit personal `hyprpaper.conf`, enable upstream
`hyprpaper.service`, or add compositor startup commands. The shell records the socket belonging
to its renderer at startup. When that service stops, it removes the same socket
only if it has stopped accepting connections. An existing socket from a
different instance or an unverified earlier run still blocks startup.
Other wallpaper renderers cannot all be detected automatically. Avoid running
two desktop wallpaper features together. See [Managing HyprShelld](../managing.md)
for shell-wide start/stop instructions.

To start over, select **Reset…**, review the confirmation, then choose
**Reset wallpapers**. This immediately turns off management, clears assignments and the folder list, and restores rotation and transition defaults. **Cancel** leaves everything unchanged.
Reset does not delete originals or change personal hyprpaper configuration.
