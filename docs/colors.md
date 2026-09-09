# Colors and color picker

Open **Settings → Appearance → Colors**, or search Settings for Colors.
Colord generates the paired light/dark colors consumed by Settings and shell
surfaces. It does not choose a theme, change its geometry or fonts, schedule
appearance mode, render a wallpaper, or control Night Light.

## Choose a source

- **Preset:** the existing HyprShelld palette is the default. Blue, Purple,
  Pink, Red, Orange, Yellow, Green and Monochrome provide additional paired
  color palettes inspired by HyprGlassShell.
- **Custom color:** choose an exact primary color separately for light and
  dark mode. Dependent colors are generated around that primary.
- **Wallpaper:** follow the configured default image, a named display's
  configured assignment (with its normal default fallback), or select original
  light/dark source images. This is one global palette, not a different palette
  for every monitor. Static and light/dark image sources do not require
  wallpaper management to be enabled.

For **Folder rotation**, colord follows the last original image accepted by the
running wallpaper controller for that saved assignment. Both palettes derive
from that original; the current appearance still selects the active palette.
It never analyzes a folder, thumbnail, crop or transition frame. Colord does
not start the shell to obtain a selection. Until a matching runtime selection
is available, it retains the last usable palette and reports the source error.
Changing the source to a preset, custom color or explicit images is independent
of rotation and remains available while the shell is stopped.

PNG and JPEG sources use the existing constrained image decoder: at most
32 MiB, 32 megapixels and 16,384 pixels per axis. Extraction honors orientation,
normalizes tagged images to sRGB, treats untagged images as sRGB, ignores fully
transparent pixels and weights partially transparent pixels. It analyzes
original image content, not the displayed crop or a transition frame. Analysis
uses at most 150 × 150 samples and 32 quantized swatches; no image database,
Matugen, ImageMagick or network access is required.

## Preview, override and save

Both mode previews update locally. Inspect all 52 roles in their Accent,
Surface, Text/line and Status groups. A role can keep its generated value or
have an exact per-mode override; **Use generated** removes that override.
Primary colors are opaque. Roles supporting transparency retain their separate
opacity. Companion is normally derived from primary with a −40° hue offset,
and can also be overridden. Low-contrast exact overrides show warnings; they
are not silently rewritten.

Changing a source retains dormant custom colors, image choices and overrides.
**Save** persists the draft through Config1; **Discard** restores saved choices.
**Reset** restores HyprShelld color defaults without changing recent colors,
wallpapers, appearance schedules or other theme settings. A conflicting Colors
edit is visible and requires explicitly loading the saved settings.

Saving image preferences and producing a palette are separate outcomes. Missing
or unreadable images can remain saved for repair. While extraction is pending
or fails, the shell retains its last usable palette (compiled defaults when
there is no prior palette), and Colors reports the source error. **Retry saved
source** retries the saved input; **Analyze source images** refreshes a wallpaper
draft preview. No draft preview becomes the shell's palette before Save.

## Shared color picker

Click a custom primary or role swatch to edit it. The picker includes a
saturation/value plane, hue, supported opacity, standard swatches, five recent
colors, and HEX/RGB/HSL/HSV editors. Arrow keys operate the plane and sliders.
Copy formats also include unprofiled CMYK arithmetic; this is not print-color
management. HEX editing uses RGB or RGBA (alpha last); canonical saved values
store RGB and opacity separately, avoiding ambiguity with Qt's ARGB format.

**Use color** updates only the caller's draft. **Cancel**, Escape and closing leave
that draft and the clipboard unchanged. Only explicit **Copy** writes to the
clipboard. Use color and Copy remember the chosen color through Config1; merely
dragging a control or sampling the screen does not. Standalone picker history
is best effort when Config1 is unavailable; this does not prevent color editing.

**Pick from screen** hides the picker before invoking the fixed `hyprpicker`
executable, with no automatic-copy option. A sample returns to the picker for
review. Cancellation or a capture error restores the previous draft. The
development dependency is `hyprpicker>=0.4.7`; real click/Enter/Escape behavior,
output changes, fractional scaling and rotation still require live-session
qualification. Synthetic tests do not establish that hardware acceptance.

When surfaced is running it also provides the `hyprshelld:color-picker` global
shortcut action for the same standalone picker. No key combination is installed
or replaced automatically. The Settings picker does not require surfaced.

## Palette data

The read-only `hyprshelld-colors` CLI prints the current Color1 snapshot, or
generates paired colors without changing preferences:

```sh
hyprshelld-colors
hyprshelld-colors --preset purple --mode light
hyprshelld-colors --seed '#3b82f6'
```

Generated JSON contains light/dark/current role palettes, application color
aliases and ANSI-16 colors. All derive from the same resolved pair and honor
role overrides in the current snapshot. This command does not write application
theme files, run reload hooks, change compositor Lua or recolor wallpapers.
Those remain separately owned consumers, not additional colord responsibilities.
