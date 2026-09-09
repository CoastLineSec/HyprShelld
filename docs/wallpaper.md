# Wallpaper

[User guide](index.md)

Open **Settings → Wallpaper** to choose local images for the desktop. Hyprpaper
renders the wallpapers; HyprShelld supplies the settings, per-display choices,
and runtime controller. Wallpaper management starts **off**.

## Choose a wallpaper

1. Select **All displays · default**, use **Single image**, and choose a local
   PNG or JPEG image.
2. Choose **Cover**, **Contain**, or **Tile**.
3. Turn on **Manage wallpapers with HyprShelld** when you want the shell to own
   wallpaper rendering. If another desktop manages your wallpaper, turn off
   that desktop's wallpaper feature first.
4. Select **Save & apply** when the shell is running, or **Save preferences**
   while it is stopped.

The preview changes only your draft. Images are checked before saving and again
before runtime application. Unsupported, corrupt, missing, or oversized images
produce an error and do not replace the saved preferences. PNG/JPEG files are
limited to 32 MiB, 32 megapixels, and 16,384 pixels on either axis.
JPEGs must end with their closing image marker; truncated streams and files
with data appended after that marker are rejected.

Images remain in their original location. They are not imported, moved, or
deleted. Moving a source image can make a saved wallpaper unavailable. This
feature does not automatically scan your home directory, use the Searchd index, download
images, or index embedded image metadata.

Only selected files and their immediate parent directories are watched for
runtime source changes. If an entire
parent directory is moved away and restored, use **Retry saved wallpapers** to
refresh it. Previews use bounded, in-memory thumbnails from the validated image,
not a second decode of the original file by the Settings page.

## Browse chosen folders

Add a local folder in the wallpaper library, then select it to browse its
PNG/JPEG images. Only the selected folder is read: subfolders, hidden entries,
and symbolic links are not followed. There is no background library scan or
Searchd indexing. Use **Refresh** to pick up files added, removed, or replaced
while the page is open.

Save up to 16 chosen folders. The library shows 24 thumbnails per page in
stable, case-sensitive filename order. A folder with more than 4,096 image
candidates, 20,000 directory entries, or a 2 MiB listing is reported as too
large; its contents are not silently cut off. Choose a smaller folder instead.
Unavailable or corrupt images show an error instead of a selectable thumbnail.
Folder enumeration and image decoding use bounded, short-lived helpers so
Settings remains responsive. Thumbnails stay in memory for the current page;
the original images remain in place.

Choose the default assignment or an editable display override before selecting
a thumbnail. With **Follow appearance**, explicitly select the light or dark
image to replace. Selection changes only that draft image: it does not enable
management, save preferences, or immediately change the desktop.

The chosen-folder list is saved together with the wallpaper preferences.
Removing a folder only removes it from this list; it does not delete any files
or clear wallpaper assignments that reference its images. Missing folders
remain in the saved list until you remove them. Discarding changes restores the
saved list and image selections. Browsing also works while the shell is stopped.
Saving only a folder-list change does not reapply wallpapers or retry the renderer.

## Rotate a folder

1. Select the default assignment or an editable display override.
2. Choose **Folder rotation**, then choose a folder from the saved list or use
   **Choose another folder…**.
3. Choose **At an interval** (1–1440 minutes; default 5) or **Daily**, with a
   24-hour local time such as `09:00`.
4. Save. Rotation runs only while wallpaper management and the shell are on.

Images follow the same stable, case-sensitive filename order and folder limits
as the browser above. Previous and Next wrap at either end. Each rotation step
reads a fresh bounded listing, so added and removed files are picked up without
a permanent index. At most 32 candidates are validated in a step, with a
15-second preparation limit. Missing, empty, oversized or unusable folders
report an error and retain the last working wallpaper where possible. Use
**Retry saved wallpapers** after repairing the folder.

**Pause automatic changes** is a draft setting saved with the assignment.
With no unsaved edits, the **Pause/Resume** action saves just that preference;
**Previous/Next** changes the running selection immediately, including while
paused, without changing saved preferences or unpausing. Runtime actions are
disabled while applying, for stopped/inactive assignments, or when the saved
revision has changed. An inherited display uses the default rotation: select
**All displays · default** to control it, or enable a separate display override.

Schedules use the computer's clock. Sleep and forward clock jumps combine
missed changes into one, never a burst. A backward clock correction restarts an
interval; daily rotation does not repeat an already-consumed local date. Daily
times in a daylight-saving gap move forward by the gap, and repeated times use
the first occurrence. Changing timezones schedules the next local daily time.
Manual navigation restarts the interval or selects the next daily occurrence.
Changing only the schedule or pause preference retains the selected image.

Rotation, Single image and Follow appearance retain each other's inactive
choices. Removing a folder from the browser list does not clear a rotation
assignment. The selected image is runtime state, not a rewritten preference:
after a restart HyprShelld tries an already-reported image in the folder, then
the first valid filename. The preview shows the accepted original image for
the saved assignment; an unsaved different folder is not previewed as active.
Browsing thumbnails while in rotation mode does not select a single wallpaper.

Colord can follow this accepted original image when its source is the default
wallpaper or this display's assignment. It does not extract from the folder,
preview, crop or transition frame; see [Colors](colors.md).

## Switch images with light and dark appearance

1. Select the default assignment or a display override.
2. Choose **Follow appearance**.
3. Choose both a **Light image** and a **Dark image**, then select their shared
   fit mode.
4. Save the preferences.

The shell's effective appearance selects the image: light uses the light image,
and dark uses the dark image. Configure the appearance preference and its
desktop, fixed-time, or sunrise/sunset automation in **Settings → Appearance**.
Wallpaper uses that same resolved mode; it has no separate appearance schedule
and does not change Night Light or screen color temperature.

Both images are validated before saving a new pair. The two preview cards let
you inspect them without switching the actual shell appearance. Choosing
**Single image** again retains the pair, and choosing **Follow appearance**
retains the single image. Each display can select its own mode, or inherit the
complete default assignment. Changes in appearance do not rewrite preferences
or restart hyprpaper.

Only the currently selected member of a saved pair is watched and prepared for
runtime use. If it is missing or corrupt at switching time, the error is shown
and an already-rendered wallpaper is retained where possible. An unavailable
display override with no existing reported wallpaper may use the default image
for the same appearance mode. The opposite member of a pair is not silently
substituted. If the shared appearance authority is unavailable, paired wallpaper
changes pause rather than guessing a new mode; saving a disabled configuration
remains possible.

Desktop following depends on the selected Qt platform theme. When it reports
no qualified light preference, appearance falls back to dark. In particular,
the supported qt6ct setup does not become light merely because an unrelated
portal preference is light. Manual light/dark and the existing appearance
schedules remain available; see [Appearance automation](appearance-automation.md).

## Use the built-in Quiet Peaks pair

The package includes **Quiet Peaks**, a coordinated mountain wallpaper pair.
Select **All displays · default** or an editable display override, then choose
**Use day/night pair** in **Quiet Peaks · built in**. This selects
**Follow appearance** and fills both image choices for that assignment.
The day/night previews let you inspect the artwork without changing the desktop.

Selection changes only your draft. It preserves the assignment's fit and single
image, other displays, chosen folders, transitions, and management's current
on/off state. Select **Save & apply** or **Save preferences** to save the pair;
if management is off, turn it on explicitly when you want wallpaper rendering.
**Discard changes** restores the previous saved choices. Installing or upgrading
HyprShelld does not automatically select this pair or change saved assignments.

The original [light](../data/wallpaper/backgrounds/quiet-peaks-light.png) and
[dark](../data/wallpaper/backgrounds/quiet-peaks-dark.png) PNGs are bundled under
`share/hyprshelld/wallpaper/backgrounds` in the installation prefix. Their native
sizes are 1671 × 941 and 1672 × 941 respectively; Cover and Contain scale them
for the display. Both include a faint bottom-left Manrope HyprShelld watermark
and a terrain-embedded Hyprland emblem with fixed blue/turquoise brand colors.
Colord can extract shell colors from these originals but does not recolor them.

If either bundled file is missing or unreadable when Settings opens, the pair
cannot be selected. Repair or reinstall the package, then reopen Settings, or
choose your own valid PNG/JPEG images. A failed image check shows a warning;
the files are checked again on Save, and invalid images cannot replace the saved
preferences.

## Animate wallpaper changes

The **Wallpaper transitions** card selects one style for all displays and for
both manual changes and appearance-linked changes:

- **None** switches immediately.
- **Crossfade** blends between images (the default).
- **Slide** pushes the old image aside.
- **Soft wipe** reveals the new image along a soft edge.
- **Zoom fade** adds a subtle zoom to the blend.
- **Circle reveal** opens outward from the center.

Duration is 100–2000 ms, initially 500 ms. Slide and Soft wipe also offer Left,
Right, Up and Down, initially Left. Unused timing and direction choices are
retained. **Play preview** uses two built-in landscapes inside Settings only;
it neither saves nor changes the desktop. **Reset transitions** restores the
default draft; save to persist it. Saving only transition preferences does not
reapply unchanged wallpapers. Disabling animations in Appearance suppresses
wallpaper motion without erasing the selected effect.

Hyprpaper remains the permanent renderer. The existing shell surface process
briefly draws an input-transparent transition behind normal windows and
default-order Bottom controls, without taking keyboard focus or reserving
space. Its two images are prepared by the existing constrained image helper;
original files are never changed. Cover, Contain and Tile retain their chosen
fit. At most one display transitions at a time; multi-display changes are not
frame-atomic. Idle wallpapers do not run a continuous animation.

Animated presentation needs the running shell and an applied managed Hyprland
generation containing the wallpaper layer rules. The generated rules disable
Hyprland's own layer animation for `hyprpaper` and
`hyprshelld:wallpaper-transition`, and place the latter behind ordinary Bottom
controls. Upgrading the application alone does not rewrite or reload personal
compositor configuration. User-custom rules are loaded last and can override
this policy; arbitrary third-party layer ordering is not guaranteed.
The generated namespace rules remain part of the managed configuration when
wallpaper management is off; the `hyprpaper` rule also matches another instance
using that same namespace. No other wallpaper process is stopped or replaced.

Initial images, unavailable old images, disabled motion, missing layer rules,
unavailable surfaces and outputs above 4096 pixels on either axis or 8,388,608
pixels total use static changes. Unsupported graphics backends also use a
static change for shader-based effects. Settings reports animation fallback
separately from a failed wallpaper assignment. Source changes during
preparation are checked again; cancelled or superseded work cannot apply an
older queued request. A lost output or service releases its temporary images.

The selected duration controls the visual effect. Its final image is held for
an additional 500 ms before retiring the temporary surface, as a practical
settling allowance. Neither that allowance, an animation endpoint, nor
hyprpaper's accepted-path response proves physical frame presentation.

## Use different images on different displays

Select a connected display, turn on **Use different wallpapers on this display**,
and choose its images, mode, and fit. Turning the override off makes that display
inherit the complete default assignment. The default is also used for newly
connected displays without an override.

Disconnected assignments remain in the display selector. You can edit or remove
their overrides without connecting the display. Assignments use connector names
such as `DP-1`; these identify a port, not an immutable monitor. HyprShelld does
not guess which other connector should inherit an absent display's assignment.

| Fit | Result |
| --- | --- |
| Cover | Fill the output while preserving aspect ratio; crop edges as needed. |
| Contain | Show the whole image while preserving aspect ratio; unused space is black. |
| Tile | Repeat the image at its native pixel size. |

The Tile preview illustrates repetition, not exact on-monitor pixel size.
Stretch is not offered because the supported hyprpaper IPC and renderer do not
currently agree on its fit token. Wallpaper previews do not prove live output,
color management, or frame presentation.

## Understand saved and runtime status

Saving writes the complete wallpaper preferences through the settings service.
If a different Settings window changes the shared revision while you are
editing, your draft is retained and saving is blocked. **Load current settings**
explicitly discards that draft and loads the latest saved values.

Runtime status is separate. **Wallpaper requests accepted** means hyprpaper
accepted the requests; reported image paths appear per display. This is not a
frame-presented receipt or proof of the fit mode. Displays can update
independently, and a failed display does not imply every other display failed.

If an image disappears or application fails, choose a valid image and save,
or use **Retry saved wallpapers** when there are no unsaved changes. A running
renderer may retain its current image after a failed replacement. That image
cannot be promised after a renderer restart if its source no longer exists.
An unavailable override with no reported existing wallpaper may use the valid
configured default; the display remains marked as using a fallback.

## Service ownership and turning management off

The coordinator controls one fixed `hyprshelld-hyprpaper.service`; systemd
supervises upstream hyprpaper. There is no separate `wallpaperd` process.
Image preparation and native IPC use short-lived, time-limited helpers, not
additional persistent services. The package depends on hyprpaper and Hyprwire.
Saving from an independent Settings window does not start a stopped shell or
wallpaper service. Enabled choices are reconciled when the shell is running.

HyprShelld does not edit your personal `hyprpaper.conf`, enable the upstream
`hyprpaper.service`, or add compositor startup commands. An existing foreign
hyprpaper instance blocks management and is left untouched; HyprShelld does not
adopt it or kill it. Other wallpaper renderers cannot all be detected
automatically, so avoid enabling two desktop wallpaper features together.

Turning off **Manage wallpapers with HyprShelld** and saving stops only the
owned companion and retains your image choices. **Reset…** is a separate
confirmed action: it turns management off and clears the default, all display
assignments, and the chosen-folder list, and restores rotation and transition defaults,
without deleting images or personal configuration.

## Development verification

Single-image, appearance-linked, rotation, transition and folder-library wallpaper
settings have isolated configuration, runtime and QML tests. Rotation also has
injected-clock interval/DST checks and private-bus colord integration tests.
Transition effects
also have synthetic nested GPU tests. These do not replace live multi-monitor,
physical display or human visual acceptance.
