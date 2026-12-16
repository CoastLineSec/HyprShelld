# Colors and color picker

[User guide](index.md) · [Settings basics](settings.md)

Make HyprShelld your own with a preset, a wallpaper-derived palette or exact
colors. Open **Settings → Appearance → Colors**, or choose **Colors** in
Searchd's **Settings** category.

Every choice has a light and a dark palette. [Color mode](appearance-automation.md)
decides which one is active; this page changes the colors inside those palettes.
It does not change fonts, layout, wallpaper artwork, Night Light or the colors
of unrelated applications.

Settings, Calendar and Email use the same saved colors for windows, controls,
links, selections and disabled items. **Background text** is for the window
background and **Surface text** is for controls and cards. Running applications
keep the last usable colors while the color service restarts. On Hyprland,
[managed dialogs](appearance.md#hyprland-dialogs) also follow the active palette.

![Colors settings with preset choices, light and dark previews, and the palette selector for role overrides](assets/guides/colors.png)

The Colors page with sample settings. Individual roles and **Save colors** are
farther down the same scrolling page.

## Choose a source

### Use a preset

1. In **Palette source**, set **Generate colors from** to **Preset**.
2. Select **HyprShelld**, **Blue**, **Purple**, **Pink**, **Red**, **Orange**,
   **Yellow**, **Green** or **Monochrome**.
3. Compare the **Light palette** and **Dark palette** previews.
4. Choose **Save colors** at the bottom of the page.

**HyprShelld** is the default. Switching presets keeps any color-role overrides;
if a particular swatch does not change, check whether it is marked **Overridden**.

### Start with your own primary colors

1. Set **Generate colors from** to **Custom color**.
2. Select **Light primary**, choose a color, then choose **Use color**.
3. Repeat for **Dark primary** and choose **Save colors**.

These two primary colors stay exact and opaque. HyprShelld generates related
accents and text colors around them. Companion normally begins with a −40° hue
offset from primary, with adjusted saturation and lightness. You can override
Companion or any other role independently.

### Use colors from a wallpaper

1. Set **Generate colors from** to **Wallpaper**.
2. Choose a **Color-source image** option:

   | Option | Image used for the palette |
   | --- | --- |
   | **Configured default** | The default assignment saved in Wallpaper settings. |
   | **Configured display** | The saved assignment for the exact connector you enter, such as `DP-1`, or that display's normal default fallback. It does not follow the focused display. |
   | **Choose images** | The originals selected with **Choose light image…** and **Choose dark image…**. Choose both; the same image may be used for both modes. |

3. Wait for analysis and inspect both previews. Use **Analyze source images**
   to refresh the draft preview when needed.
4. Choose **Save colors**.

This creates one shared palette pair for the whole shell, not separate colors
for each monitor. A single wallpaper generates both palettes from that image;
a light/dark assignment uses each mode's original image. Saving Colors does not
change the assignments in [Wallpaper settings](wallpaper.md).

Static and light/dark sources work with wallpaper management off. For a
**Folder rotation** assignment, Colors instead needs the original image last
accepted by the running wallpaper controller for that saved assignment. Both
palettes derive from that selected original. It does not analyze the folder or
start the shell to obtain a selection. Until a matching selection is available,
the existing usable palette is retained and the source status explains why.
Use **Choose images**, a preset or custom colors if you want to work independently
of the running rotation.

### Image requirements and privacy

Use readable local PNG or JPEG originals within all of these limits:

- 32 MiB per file;
- 32 megapixels when decoded; and
- 16,384 pixels on either axis.

Analysis respects image orientation and converts tagged images to sRGB;
untagged images are treated as sRGB. Fully transparent pixels are ignored and
partially transparent pixels contribute according to their opacity. Extraction
uses a small sample of the original, not the displayed crop, a thumbnail or a
transition frame, so the selected accents need not match the largest visible
area of a cropped wallpaper.

Analysis is local, with at most 150 × 150 samples and 32 extracted swatches.
It creates no persistent image database and requires no online color service,
Matugen or ImageMagick. The saved preferences retain your selected image paths.
The palette service's systemd unit restricts new sockets to Unix sockets.
Each image worker receives the
selected path and a fixed locale. Its launch closes inherited file descriptors
and clears desktop environment variables, including session bus and agent addresses.

## Preview, override and save

The two previews are drafts until you save. To fine-tune a color:

1. In **Color roles**, choose **Light palette** or **Dark palette**.
2. Find the role under **Accents**, **Surfaces**, **Text and outlines** or
   **Status colors** and select its swatch.
3. Edit it in the picker and choose **Use color**.
4. Review the preview and any contrast warning, then choose **Save colors**.

All 52 roles are available. **Primary** is opaque; other roles expose an
**Opacity** control. Foreground and container roles let you tune a button's
text and background separately. Exact overrides are preserved even when they
produce low contrast: the warning asks you to review the combination, rather
than silently replacing your color.

For a colored shell border, edit **Text and outlines → Outline** in each
palette. The bar, Full launcher, Search bar and standalone picker share this
color; it also affects other outline uses. Border visibility and width stay in
[Bar settings](bar.md). This does not recolor Hyprland window borders.

To undo changes:

- **Use generated** removes one role override from the draft.
- **Clear overrides** clears overrides for the currently selected palette only.
- **Discard changes** reloads all saved Colors choices.
- **Reset colors…**, followed by **Reset** in the confirmation dialog, immediately
  saves the HyprShelld defaults and clears both palettes' overrides. Recent
  colors, wallpapers, appearance mode and schedules stay unchanged.

The first two actions still need **Save colors**. Switching sources preserves
the other source choices and overrides, so you can return to them later.

If Colors is changed in another Settings window while you have a draft,
**Load saved colors** explicitly replaces that draft with the newer saved
choices. An unavailable settings service disables saving and retains the draft.
See [Settings basics](settings.md) for save failures and recovery.

## Shared color picker

Select a primary or role swatch to open **Choose a color**. Drag the
saturation/brightness plane, adjust **Hue**, and use **Opacity** when available.
You can also choose **Standard colors**, one of five **Recent colors**, or
enter an exact **HEX**, **RGB**, **HSL** or **HSV** value.

![Choose a color dialog with saturation and brightness plane, hue slider, HEX entry, Copy, Pick from screen and standard swatches](assets/guides/color-picker.png)

The picker editing an opaque primary color. Scroll inside the dialog for any
lower controls; transparency controls appear only for roles that allow it.

Use Tab to move between controls and the arrow keys to adjust the plane or
sliders. In the value field, Enter accepts a valid color. For eight-digit HEX,
opacity comes last: `#RRGGBBAA`, not Qt's ARGB order. A six-digit value such as
`#3B82F6` is opaque.

**Use color** updates the calling draft; it does not save the entire palette.
**Cancel**, Escape or closing the picker leaves that draft unchanged. Only
**Copy** or **Copy unprofiled CMYK** writes to the clipboard. A later Cancel does
not undo a copy you already requested. CMYK is an unprofiled arithmetic
conversion, not a print-ready color-management result.

Accepting or successfully copying a color remembers it in the five-color recent
list. Dragging controls or sampling without accepting/copying does not. Recent
colors are separate from the palette draft: discarding Colors or resetting the
palette does not remove them.

### Pick a color from the screen

1. Choose **Pick from screen**. The picker hides while `hyprpicker` samples the
   screen in your Wayland session.
2. Select a color. The picker returns with the sample ready to review.
3. Choose **Use color** to update the draft, or **Copy** to copy it explicitly.

Screen sampling requires [hyprpicker](https://wiki.hypr.land/Hypr-Ecosystem/hyprpicker/)
0.4.7 or newer. Sampling never automatically
copies the color. Cancellation, failure or the two-minute timeout restores the
picker without accepting a new color. If sampling fails, check the dependency
and active Wayland session, retry, or enter a value manually. Display scaling,
rotation and output changes can affect the upstream sampler; they are not
verified by the palette preview.

### Open the standalone picker

With the shell running, the global action `hyprshelld:color-picker` opens the
same picker independently of Settings. It installs no default key combination.
To open it from a terminal in your Hyprland Lua session:

```sh
hyprctl dispatch 'hl.dsp.global("hyprshelld:color-picker")'
```

This opens the picker; it does not sample the screen or copy a color. The
managed [Shortcuts & Submaps](keyboard-shortcuts.md) action list does not
offer this picker action.

The standalone picker's **Use color** remembers the color; it does not change
the shell palette. **Copy** is still the explicit clipboard action. If saved
preferences are unavailable, editing and copying can continue, but recent
colors may not be saved. The picker inside Settings does not require the bar
or launcher to be running.

## If colors do not update

Saving preferences and producing a palette are separate outcomes. A valid image
path can be saved even when its file is missing or unreadable. During analysis
or after a source failure, the shell keeps its last usable colors; without a
previous palette it uses the built-in defaults.

- Check **Saved palette ready** or the saved-palette error at the bottom of Colors.
- Repair a missing image or choose a readable replacement within the image limits.
- Choose **Retry saved source** to retry the saved selection. **Analyze source
  images** refreshes only the current draft preview.
- For a rotation source, check that wallpaper management and the shell are
  running and that Wallpaper reports an accepted image for the saved assignment.
- If one role remains unchanged, remove its override with **Use generated** and save.
- If the wrong mode is active, check **Color mode** and **Using Light / Using Dark**
  in [Appearance automation](appearance-automation.md), not the palette editor's
  light/dark selector.

The color service can be unavailable while local editing and saving remain
available. A saved preference is not a promise that extraction has succeeded.

## Palette data

The `hyprshelld-colors` utility can print the current palette or generate a pair
without changing saved preferences:

```sh
hyprshelld-colors
hyprshelld-colors --preset purple --mode light
hyprshelld-colors --seed '#3b82f6'
```

The first command requires the running color service. The other
two generate locally without a running shell. Use one preset or seed, not both.
`--mode` selects the generated output's current alias; it neither changes your
desktop's mode nor removes the other palette. Its default is `dark`, and it is
only accepted with `--preset` or `--seed`.

JSON output includes the light, dark and current palettes, application aliases
and ANSI-16 colors. The current snapshot includes saved role overrides;
generated examples use the supplied preset or seed instead of your preferences.
The utility does not write application themes, run reload hooks, change
compositor Lua or recolor wallpaper artwork.

The current snapshot can include selected source-image paths. Review it before
sharing output publicly.

Return to the [User Guide](index.md), [Appearance](appearance.md) or
[Wallpaper](wallpaper.md).
