# Use different wallpapers on each display

[User guide](../index.md) · [Wallpaper](../wallpaper.md)

## Use the built-in Quiet Peaks pair

The Quiet Peaks pair shows the same mountains by day and night.

1. Select the default assignment or an editable display override.
2. In **Quiet Peaks · built in**, select **Use day/night pair**.
3. Review the **Day · light appearance** and **Night · dark appearance** previews.
4. Save. Turn on management separately if it is currently off.

This fills the two images and selects **Follow appearance** for that assignment.
It preserves its fit and inactive single-image/rotation choices, other displays,
folders, transitions, and management's on/off state. Installing or updating
HyprShelld does not automatically select this pair. **Discard changes** restores
the previous saved choices before you save.

The original [day image](../../data/wallpaper/backgrounds/quiet-peaks-light.png)
is 1671 × 941 pixels. The [night image](../../data/wallpaper/backgrounds/quiet-peaks-dark.png)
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
3. Choose its mode, image or folder, and fit. Then save.

Displays without an override inherit the entire default assignment, including
its mode, fit, and rotation schedule. Newly connected displays do the same.
For an inherited display, edit **All displays · default** or enable the display’s override to unlock the image controls.

Turning the override off and saving removes that display's separate choices
and restores inheritance. It does not merely pause the override.

Disconnected assignments remain in the selector as **not connected**. You can
edit them or remove their override while disconnected. Up to 32 overrides can
be saved. Connector names identify ports. Changing ports can change the assignment.
HyprShelld does not transfer an absent display's choice to another connector.
Use **Refresh displays** if the connected-display list needs updating.

## Browse chosen folders

The **Wallpaper folders** library is for choosing individual images. Adding a
folder does not enable automatic rotation or Searchd indexing.

1. Select a default assignment or editable display override.
2. Under **Wallpaper folders**, select **Add folder…**, then choose a local folder.
3. Select that folder in the list. Use **Previous page** and **Next page** to
   browse. **Refresh** reads it again after files change.
4. For **Follow appearance**, explicitly select **Light image** or **Dark image**
   in the library before choosing a thumbnail. For **Single image**, select the
   thumbnail directly.
5. Save to keep the folder list and image choice.

Keyboard users can Tab to a thumbnail and press Space or Enter to select it.
Selection changes only the current draft image. It does not save or enable
management. You can browse the library during **Folder rotation**.
choose its folder in the rotation card instead.

Only the selected folder's immediate visible PNG/JPEG files are listed. Hidden
entries, symlink entries, and subfolders are not included. A selected folder
that is itself a symlink is rejected. There is no background library scan.
Browsing a configured folder requires Settings to have loaded its preferences.
Thumbnails stay in memory for the current page.

**Remove folder** removes the folder only from the draft library list. Saving
that change neither deletes files nor clears image or rotation assignments
that use them. Missing folders stay listed until removed. Saving only the
folder list does not reapply wallpapers or retry a failed renderer.
