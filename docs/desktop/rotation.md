# Rotate a wallpaper folder

[User guide](../index.md) · [Wallpaper](../wallpaper.md)

## Rotate a folder

1. Select the default assignment or an editable display override.
2. Set **Wallpaper mode** to **Folder rotation**.
3. Choose a listed **Rotation folder**, or select **Choose another folder…**.
4. Under **Change wallpaper**, pick the rotation schedule.

   - **Interval in minutes** accepts 1–1440. The default is 5 minutes.
   - **Daily time · Local time** uses hour and minute selectors following your
     shared [time format](../time.md). The default is 9 AM.

5. Save. Rotation runs only while management and the shell are on.

**Choose another folder…** also adds that folder to the draft **Wallpaper
folders** library. If the button is
unavailable because the list is full, select an existing folder or remove an
unneeded library entry first. Removing a library entry does not clear a rotation
assignment that already uses it.

The running wallpaper and **Next automatic change** appear with the rotation
status. The preview shows the accepted image for the saved folder. It does not
pretend an unsaved different folder is already active. Folder availability and
usable images are checked at runtime, so a saved rotation can still report an
empty, missing, or unusable folder.

Images follow stable, case-sensitive filename order and wrap at either end.
Each change reads a fresh listing, so added and removed files are picked up
without a permanent index. Prefix names with numbers if you want an explicit
order, for example `01-dawn.jpg`, `02-day.jpg`, and `03-dusk.jpg`.

### Pause or change an image manually

- **Pause automatic changes** edits the assignment's saved pause preference.
  Save the draft to use it.
- With no unsaved changes, **Pause** or **Resume** saves only that preference.
  It does not enable management or apply other draft edits.
- **Previous** and **Next** change the running image immediately, even while
  paused. They do not unpause rotation or change the saved folder and schedule.

Rotation starts unpaused. Resuming can make one immediate change if a scheduled
time passed while paused. It does not replay every missed change.

Save or discard edits before using these buttons. Previous/Next also require
an active saved rotation and are unavailable while applying or while its
settings are out of date. To control inherited rotation, select
**All displays · default**.

Changing only the schedule or pause preference keeps the selected image.
Manual navigation restarts the interval, or schedules the next daily occurrence.
After a restart, HyprShelld tries an image already reported in the chosen folder,
then the first usable filename. The selected image is not a saved preference.

### Clock changes and unsuccessful steps

Schedules use this computer's clock. Sleep and forward clock jumps combine
missed changes into one, never a burst. A backward correction restarts an
interval. Daily rotation does not repeat a consumed local date. A daily time
in a daylight-saving gap moves forward by that gap. A repeated time uses the
first occurrence. A timezone change schedules the next local daily time.

Rotation skips damaged candidates, but checks at most 32 per step and allows
15 seconds for preparation. Empty, oversized, or unusable folders report an
error and retain the existing image where possible. Remove damaged files or
choose a smaller folder, then use **Retry saved wallpapers** after saving or
discarding edits.

[Colors](../colors.md) can follow the last accepted original for the default or a
selected display's rotation. It does not extract from a folder thumbnail,
screen crop, or transition frame, and does not recolor the source image.
