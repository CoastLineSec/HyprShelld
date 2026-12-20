# Wallpaper

[User guide](index.md)

Choose one image, a light/dark pair, or a rotating folder in
**Settings → Wallpaper**. Each display can follow the default or have its own
choice. [Hyprpaper](https://wiki.hypr.land/Hypr-Ecosystem/hyprpaper/) renders the
desktop; [Colors](colors.md) can separately derive
shell colors from the original image without changing the artwork.

## Before you begin

Wallpaper management starts **off**. With the shell running, you can browse,
preview, and save choices before enabling management. Rendering and rotation
require a Hyprland session and the installed hyprpaper dependency. See
[Installation](installation.md) and [Managing HyprShelld](managing.md).

If another desktop or wallpaper application manages your background, turn off
its wallpaper feature before enabling this one. HyprShelld does not stop or
reconfigure another desktop's services. Animated transitions have
[additional requirements](#animate-wallpaper-changes); static wallpapers do not
require taking control of your Hyprland configuration.

## Choose a wallpaper

1. Under **Display & image**, select **All displays · default**.
2. Set **Wallpaper mode** to **Single image**, then select **Choose image…**
   and pick a local PNG or JPEG.
3. Choose an **Image fit** from the table below.
4. Turn on **Manage wallpapers with HyprShelld** if you want to start using it.
5. Select **Save & apply**. The button reads **Save preferences** when management
   is off. Saving requires the running configuration service.

| Image fit | Result |
| --- | --- |
| Cover | Fill the display without changing the image's aspect ratio; crop edges as needed. |
| Contain | Show the whole image without changing its aspect ratio; unused space is black. |
| Tile | Repeat the image at its native pixel size. |

The preview is a draft, not a live desktop change. Save checks the selected
images; the running shell checks them again before applying. Invalid selections
leave the saved choices unchanged. **Discard changes** restores your saved
preferences. Tile's preview illustrates repetition, not exact on-display size.
Stretch, animated image playback, and video wallpapers are not offered.

Files stay in their original location: they are not imported, moved, or deleted.
Keep selected images at a stable path. See [Image and folder limits](#image-and-folder-limits)
if a file cannot be selected or saved.

## Switch images with light and dark appearance

1. Select **All displays · default**, or an editable display override.
2. Set **Wallpaper mode** to **Follow appearance**.
3. Select **Choose light image…** and **Choose dark image…**, then choose the
   shared **Image fit**.
4. Save the preferences, enabling management if you want to render them.

![Wallpaper Settings with Follow appearance selected and separate light and dark image previews.](assets/guides/wallpaper-pair.png)

*Settings page viewport with sample choices. These are draft previews, not a
capture of the desktop wallpaper.*

Light appearance uses the light image; dark appearance uses the dark image.
Choose manual light/dark, desktop following, a fixed-time schedule, or
sunrise/sunset switching in **Settings → Appearance**. See
[Appearance automation](appearance-automation.md) for those controls and
desktop-theme limitations. Wallpaper follows the same resolved mode: it has no
separate light/dark clock and does not change Night Light or screen temperature.

Both images are checked before a new pair is saved. The two previews let you
inspect the pair without changing the shell's appearance. Switching between
**Single image**, **Follow appearance**, and **Folder rotation** retains the
inactive modes' choices within that assignment. Changing appearance does not
rewrite the saved preferences or restart hyprpaper.

If the selected light or dark image becomes unavailable, the previous wallpaper
is retained where possible; HyprShelld does not silently substitute the opposite
member. If shared appearance becomes unavailable and the saved configuration
includes a **Follow appearance** assignment, wallpaper changes pause instead of
guessing a mode. You can still turn management off and save.

## Use the built-in Quiet Peaks pair

Quiet Peaks provides coordinated day and night mountain views:

1. Select the default assignment or an editable display override.
2. In **Quiet Peaks · built in**, select **Use day/night pair**.
3. Review the **Day · light appearance** and **Night · dark appearance** previews.
4. Save. Turn on management separately if it is currently off.

This fills the two images and selects **Follow appearance** for that assignment.
It preserves its fit and inactive single-image/rotation choices, other displays,
folders, transitions, and management's on/off state. Installing or updating
HyprShelld does not automatically select this pair. **Discard changes** restores
the previous saved choices before you save.

The original [day image](../data/wallpaper/backgrounds/quiet-peaks-light.png)
is 1671 × 941 pixels; the [night image](../data/wallpaper/backgrounds/quiet-peaks-dark.png)
is 1672 × 941. Cover and Contain scale them for your display. Both have a faint
bottom-left Manrope HyprShelld watermark and a terrain-embedded Hyprland emblem
in fixed blue/turquoise colors. Colord can extract shell colors from these
images, but does not recolor the emblem or wallpaper.

If either bundled image is missing, unreadable, or fails validation, repair or
reinstall the package and reopen Settings, or choose your own PNG/JPEG pair.

## Use different images on different displays

1. In **Display & image**, select a display such as `DP-1`.
2. Turn on **Use different wallpapers on this display**. The new override
   starts with a copy of the default assignment.
3. Choose its mode, image or folder, and fit; then save.

Displays without an override inherit the entire default assignment, including
its mode, fit, and rotation schedule. Newly connected displays do the same.
An inherited display's image controls are disabled: edit
**All displays · default**, or enable the display's override first.

Turning the override off and saving removes that display's separate choices
and restores inheritance. It does not merely pause the override.

Disconnected assignments remain in the selector as **not connected**. You can
edit them or remove their override while disconnected. Up to 32 overrides can
be saved. Connector names identify ports, not permanent monitor identities;
HyprShelld does not transfer an absent display's choice to another connector.
Use **Refresh displays** if the connected-display list needs updating.

## Browse chosen folders

The **Wallpaper folders** library is for choosing individual images. Adding a
folder does not enable automatic rotation or Searchd indexing.

1. Select a default assignment or editable display override.
2. Under **Wallpaper folders**, select **Add folder…**, then choose a local folder.
3. Select that folder in the list. Use **Previous page** and **Next page** to
   browse; **Refresh** reads it again after files change.
4. For **Follow appearance**, explicitly select **Light image** or **Dark image**
   in the library before choosing a thumbnail. For **Single image**, select the
   thumbnail directly.
5. Save to keep the folder list and image choice.

Keyboard users can Tab to a thumbnail and press Space or Enter to select it.
Selection changes only the current draft image; it does not save or enable
management. While **Folder rotation** is selected, the library is browsing-only:
choose its folder in the rotation card instead.

Only the selected folder's immediate visible PNG/JPEG files are listed. Hidden
entries, symlink entries, and subfolders are not included; a selected folder
that is itself a symlink is rejected. There is no background library scan.
Browsing a configured folder requires Settings to have loaded its preferences.
Thumbnails stay in memory for the current page.

**Remove folder** removes the folder only from the draft library list. Saving
that change neither deletes files nor clears image or rotation assignments
that use them. Missing folders stay listed until removed. Saving only the
folder list does not reapply wallpapers or retry a failed renderer.

## Rotate a folder

1. Select the default assignment or an editable display override.
2. Set **Wallpaper mode** to **Folder rotation**.
3. Choose a listed **Rotation folder**, or select **Choose another folder…**.
4. Set **Change wallpaper** to **At an interval** or **Daily**:

   - **Interval in minutes** accepts 1–1440; the default is 5 minutes.
   - **Daily time · Local time** uses hour and minute selectors following your
     shared [time format](time.md). The default is 9 AM.

5. Save. Rotation runs only while management and the shell are on.

**Choose another folder…** also adds that folder to the draft **Wallpaper
folders** library. The shared 16-folder limit applies: if the button is
unavailable because the list is full, select an existing folder or remove an
unneeded library entry first. Removing a library entry does not clear a rotation
assignment that already uses it.

The running wallpaper and **Next automatic change** appear with the rotation
status. The preview shows the accepted image for the saved folder; it does not
pretend an unsaved different folder is already active. Folder availability and
usable images are checked at runtime, so a saved rotation can still report an
empty, missing, or unusable folder.

Images follow stable, case-sensitive filename order and wrap at either end.
Each change reads a fresh listing, so added and removed files are picked up
without a permanent index. Prefix names with numbers if you want an explicit
order, for example `01-dawn.jpg`, `02-day.jpg`, and `03-dusk.jpg`.

### Pause or change an image manually

- **Pause automatic changes** edits the assignment's saved pause preference;
  save the draft to use it.
- With no unsaved changes, **Pause** or **Resume** saves only that preference.
  It does not enable management or apply other draft edits.
- **Previous** and **Next** change the running image immediately, even while
  paused. They do not unpause rotation or change the saved folder and schedule.

Rotation starts unpaused. Resuming can make one immediate change if a scheduled
time passed while paused; it does not replay every missed change.

Save or discard edits before using these buttons. Previous/Next also require
an active saved rotation and are unavailable while applying or while its
settings are out of date. To control inherited rotation, select
**All displays · default**, not an inherited display row.

Changing only the schedule or pause preference keeps the selected image.
Manual navigation restarts the interval, or schedules the next daily occurrence.
After a restart, HyprShelld tries an image already reported in the chosen folder,
then the first usable filename; the selected image is not a saved preference.

### Clock changes and unsuccessful steps

Schedules use this computer's clock. Sleep and forward clock jumps combine
missed changes into one, never a burst. A backward correction restarts an
interval; daily rotation does not repeat a consumed local date. A daily time
in a daylight-saving gap moves forward by that gap; a repeated time uses the
first occurrence. A timezone change schedules the next local daily time.

Rotation skips damaged candidates, but checks at most 32 per step and allows
15 seconds for preparation. Empty, oversized, or unusable folders report an
error and retain the existing image where possible. Remove damaged files or
choose a smaller folder, then use **Retry saved wallpapers** after saving or
discarding edits.

[Colors](colors.md) can follow the last accepted original for the default or a
selected display's rotation. It does not extract from a folder thumbnail,
screen crop, or transition frame, and does not recolor the source image.

## Animate wallpaper changes

1. In **Wallpaper transitions**, choose an **Effect**:

   - **None** switches immediately.
   - **Crossfade** blends between images; this is the default.
   - **Slide** pushes the old image aside.
   - **Soft wipe** reveals the image along a soft edge.
   - **Zoom fade** adds a subtle zoom to the blend.
   - **Circle reveal** opens outward from the center.

2. Set **Duration** from 100–2000 milliseconds; the default is 500.
3. For Slide or Soft wipe, choose **Left**, **Right**, **Up**, or **Down**; Left is
   the default.
4. Use **Play preview** to try the effect inside Settings, then save.

![Wallpaper transitions card showing the landscape preview, Crossfade effect, 500-millisecond duration, and reset controls.](assets/guides/wallpaper-transitions.png)

*The actual Settings card with sample choices. Play preview uses illustrative
landscapes inside Settings and does not change the desktop.*

One effect applies to all displays, including saved image changes, appearance
switches, and rotation. The preview uses built-in landscapes, not your desktop;
it does not save or change wallpaper. **Reset transitions** restores the default
effect, timing, and direction in the draft; save to keep them. Unused timing and
direction choices are retained, and a transition-only save does not reapply an
unchanged wallpaper. Disabling animations in Appearance suppresses wallpaper
motion without erasing the chosen effect.

Animation requires the running shell and an applied managed Hyprland
configuration containing HyprShelld's wallpaper layer rules. Updating the
application alone does not change or reload your personal compositor
configuration. **Do not take control just to dismiss a transition warning:**
first read [Displays](displays.md) for the replacement and backup consequences.
Static wallpaper remains available without those rules.

Transitions sit behind normal windows without taking keyboard focus, intercepting
input, or reserving space. Hyprpaper remains the settled renderer. At most one
display transitions at a time; multiple displays do not change in the same frame.
Idle wallpapers do not animate continuously.

Settings reports a static fallback separately from an unsuccessful wallpaper
change. Initial images, missing or changed old images, disabled animations,
missing layer rules, an unavailable animation preference, unavailable shell
surfaces, and oversized outputs use a static change. The transition limit is
4096 pixels on either axis and 8,388,608
pixels total. Soft wipe and Circle reveal also need a supported graphics backend.
Other renderers may therefore switch immediately while keeping the chosen effect.

Custom Hyprland layer rules can override the managed ordering. The managed
`hyprpaper` animation rule remains present even with wallpaper management off,
and also matches another instance using that namespace. It does not stop that
instance. Check the result on each display; a Settings preview cannot confirm
on-screen timing, color management, or exact fit.

## Image and folder limits

| Selection | Supported limit |
| --- | --- |
| Image types | Static PNG and JPEG (`.png`, `.jpg`, `.jpeg` in the folder browser, case-insensitive). |
| Image size | 32 MiB, 32,000,000 pixels total, and 16,384 pixels on either axis. |
| Saved folders | 16 folders; only one selected library folder is browsed at a time. |
| Folder page | 24 thumbnails, in stable case-sensitive filename order. |
| Folder inventory | 4,096 image candidates, 20,000 total entries, and a 2 MiB listing. |

A folder beyond any inventory limit is rejected, not silently truncated.
Choose a smaller folder or shorter paths. Corrupt images appear as errors,
not selectable thumbnails. JPEGs with a truncated stream or data appended after
their closing image marker are rejected. Re-export an affected image as a clean
PNG/JPEG rather than only renaming its extension.

Wallpaper selection does not scan your home directory, download images, use the
Searchd index, or index embedded metadata. Runtime watches track selected files
and their immediate parents; for a light/dark pair only the currently selected
member is watched. Rotation reads its explicitly chosen folder on each step.
Original images and folders are never deleted by wallpaper controls.

## Understand saved and runtime status

Saving and rendering are separate. **Wallpaper requests accepted** means
hyprpaper accepted the requests. **Reported:** shows the image path it reports,
not proof of a physically presented frame or the chosen fit. Check the image on
the display when verifying appearance. Displays update independently; one
display's error does not mean every display failed.

| What you see | What to do |
| --- | --- |
| Shell stopped | Start the shell when ready. Saved choices do not start it automatically. |
| Settings changed elsewhere | Your draft is retained. **Load current settings** discards it and loads the latest saved preferences; then make your edits again. |
| Image unavailable or some displays need attention | Restore the file or choose a valid replacement. Save or discard edits, then use **Retry saved wallpapers** when offered. |
| Another hyprpaper instance is in control | Disable its owning wallpaper feature first. HyprShelld does not adopt or terminate that instance. |
| Wallpaper management unavailable | Read the message: check the Hyprland session, installed dependencies, and shared appearance state. Retry after correcting the cause. |
| Controls disabled after an update | Reconnect or update the installed services to match Settings. Do not erase saved preferences to work around an incompatible service. |

A failed replacement may leave the previous wallpaper visible. That image
cannot be promised after the renderer restarts if its source no longer exists.
An unavailable display override with no reported existing image can fall back
to the valid default, marked as a fallback. A paired default uses only the image
matching the current appearance, not its opposite member.

If an entire source parent directory was moved away and restored, use
**Retry saved wallpapers** when the error offers it. Folder browsing has its own
**Refresh** action; refreshing thumbnails does not retry desktop rendering.
For service and configuration recovery, see [Troubleshooting](troubleshooting.md).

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
Other wallpaper renderers cannot all be detected automatically; avoid running
two desktop wallpaper features together. See [Managing HyprShelld](managing.md)
for shell-wide start/stop instructions.

To start over, select **Reset…**, review the confirmation, then choose
**Reset wallpapers**. This immediately saves the reset: management turns off,
all default/display assignments and the folder list are cleared, and rotation
and transition defaults are restored. **Cancel** leaves everything unchanged.
Reset does not delete originals or change personal hyprpaper configuration.

<a id="development-verification"></a>

## Related guides

- [Appearance automation](appearance-automation.md): light/dark schedules and Night Light.
- [Colors](colors.md): wallpaper-derived palettes and the color picker.
- [Settings](settings.md): drafts, saving, and recovery.
- [Troubleshooting](troubleshooting.md): service and configuration problems.
- [Image credits](assets/guides/README.md).
