# Override colors and recover a palette

[User guide](../index.md) · [Colors](../colors.md)

## Preview, override and save

Use both previews to check a color before saving.

1. In **Color roles**, choose **Light palette** or **Dark palette**.
2. Find the role under **Accents**, **Surfaces**, **Text and outlines** or
   **Status colors** and select its swatch.
3. Edit it in the picker and choose **Use color**.
4. Review the preview and any contrast warning, then choose **Save colors**.

All 52 roles are available. **Primary** is opaque. Other roles expose an
**Opacity** control. Foreground and container roles let you tune a button's
text and background separately. A low-contrast warning lets you review the combination. Saving still preserves your exact overrides.

For a colored shell border, edit **Text and outlines → Outline** in each
palette. The bar, Full launcher, Search bar and standalone picker share this
color. It also affects other outline uses. Border visibility and width stay in
[Bar settings](../bar.md). This does not recolor Hyprland window borders.

### Undo changes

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
See [Settings basics](../settings.md) for save failures and recovery.

## If colors do not update

Saving preferences and producing a palette are separate outcomes. A valid image
path can be saved even when its file is missing or unreadable. During analysis
or after a source failure, the shell keeps its last usable colors. Without a
previous palette it uses the built-in defaults.

- Check **Saved palette ready** or the saved-palette error at the bottom of Colors.
- Repair a missing image or choose a readable replacement within the image limits.
- Choose **Retry saved source** to retry the saved selection. **Analyze source
  images** refreshes only the current draft preview.
- For a rotation source, check that wallpaper management and the shell are
  running and that Wallpaper reports an accepted image for the saved assignment.
- If one role remains unchanged, remove its override with **Use generated** and save.
- If the wrong mode is active, check **Color mode** and **Using Light / Using Dark**
  in [Appearance automation](../appearance-automation.md). The selector in Colors chooses which palette to edit.

The color service can be unavailable while local editing and saving remain
available. A saved preference is not a promise that extraction has succeeded.

## Palette data

The `hyprshelld-colors` utility can print the current palette or generate a pair
without changing saved preferences.

```sh
hyprshelld-colors
hyprshelld-colors --preset purple --mode light
hyprshelld-colors --seed '#3b82f6'
```

The first command requires the running color service. The other
two generate locally without a running shell. Supply only one preset or one seed.
`--mode` selects the generated output's current alias. It neither changes your
desktop's mode nor removes the other palette. Its default is `dark`, and it is
only accepted with `--preset` or `--seed`.

JSON output includes the light, dark and current palettes, application aliases
and ANSI-16 colors. The current snapshot includes saved role overrides.
Generated examples use the supplied preset or seed instead of your preferences.
The utility does not write application themes, run reload hooks, change
compositor Lua or recolor wallpaper artwork.

The current snapshot can include selected source-image paths. Review it before
sharing output publicly.

Return to the [User Guide](../index.md), [Appearance](../appearance.md) or
[Wallpaper](../wallpaper.md).
