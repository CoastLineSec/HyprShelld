# Choose, sample and copy a color

[User guide](../index.md) · [Colors](../colors.md)

## Shared color picker

Select a primary or role swatch to open **Choose a color**. Drag the
saturation/brightness plane, adjust **Hue**, and use **Opacity** when available.
You can also choose **Standard colors**, one of five **Recent colors**, or
enter an exact **HEX**, **RGB**, **HSL** or **HSV** value.

![Choose a color dialog with saturation and brightness plane, hue slider, HEX entry, Copy, Pick from screen and standard swatches](../assets/guides/color-picker.png)

The picker editing an opaque primary color. Scroll inside the dialog for any
lower controls. Transparency controls appear only for roles that allow it.

Use Tab to move between controls and the arrow keys to adjust the plane or
sliders. In the value field, Enter accepts a valid color. For eight-digit HEX,
enter opacity last using `#RRGGBBAA`. A six-digit value such as
`#3B82F6` is opaque.

**Use color** updates the calling draft. It does not save the entire palette.
**Cancel**, Escape or closing the picker leaves that draft unchanged. Only
**Copy** or **Copy unprofiled CMYK** writes to the clipboard. A later Cancel does
not undo a copy you already requested. CMYK uses a simple conversion without a print profile.

Accepting or successfully copying a color remembers it in the five-color recent
list. Dragging controls or sampling without accepting/copying does not. Recent
colors survive a discarded draft or palette reset.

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
rotation and output changes can affect the upstream sampler. They are not
verified by the palette preview.

### Open the standalone picker

With the shell running, the global action `hyprshelld:color-picker` opens the
same picker independently of Settings. It installs no default key combination.
You can also open the picker in a terminal during a Hyprland Lua session.

```sh
hyprctl dispatch 'hl.dsp.global("hyprshelld:color-picker")'
```

This opens the picker. It does not sample the screen or copy a color. The
managed [Shortcuts & Submaps](../keyboard-shortcuts.md) action list does not
offer this picker action.

The standalone picker's **Use color** remembers the color. It does not change
the shell palette. **Copy** is still the explicit clipboard action. If saved
preferences are unavailable, editing and copying can continue, but recent
colors may not be saved. The picker inside Settings does not require the bar
or launcher to be running.
