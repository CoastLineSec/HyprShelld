# Colors and color picker

[User guide](index.md) · [Desktop](desktop.md)

Open **Settings → Appearance → Colors**. Each source produces two palettes. Compare the light and dark previews before you save. [Color mode](appearance-automation.md) decides which palette is active.

![Colors settings with preset choices, light and dark previews, and the palette selector for role overrides](assets/guides/colors.png)

## Choose a source

Under **Generate colors from**, choose one of the following.

- **Preset** gives you a starting palette. Try **Monochrome** or return to **HyprShelld**, the default.
- **Custom color** lets you choose **Light primary** and **Dark primary** separately. Choose **Use color** for each. The shell builds the other colors around your choices.
- **Wallpaper** uses the saved default assignment, a particular display or two images you choose. This creates a single pair for the whole shell. [Set the source and check image limits](desktop/color-images.md).

## Preview, override and save

**Preview only until saved** appears on each palette with pending changes. Changing the source affects both palettes. Editing only the light primary leaves the dark palette unchanged. **Save colors** keeps the changes and **Discard changes** restores the saved values.

Under **Color roles**, pick a palette and click a swatch. Try **Background text** for window text or **Surface text** for labels on cards. Choose **Use color**, review the contrast warning if one appears and choose **Save colors**.

<a id="palette-data"></a>

If a swatch stays the same when you switch sources, check for **Overridden**. [Edit or clear individual overrides and recover a palette](desktop/palettes.md).

## Shared color picker

<a id="open-the-standalone-picker"></a>

[Enter a HEX value, pick from the screen or open the standalone picker](desktop/color-picker.md). The picker works anywhere HyprShelld offers a color swatch. Save the parent page to keep a draft.

Saved palettes also reach [managed Hyprland dialogs](appearance.md#hyprland-dialogs). You can leave your [wallpaper](wallpaper.md) unchanged.
