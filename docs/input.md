# Input

[User guide](index.md) · [Hyprland](hyprland.md)

Open **Settings → Input & devices**. Use **Input → Global** for repeat speed,
Num Lock and pointer behavior. Under **Input → Devices** you can inspect
connected hardware even before you [take control of Hyprland](displays.md#before-the-first-change-take-control).

[Mouse and touchpad](hyprland/pointer.md) · [Gestures](hyprland/gestures.md) · [Touchscreens and tablets](hyprland/tablets.md)

## Change keyboard layout or use an XKB keymap

1. Save or discard any pending Input changes, then open **Keyboard layouts**.
2. Select **Add layout**. Search by language, code or variant, such as
   `de` or `us dvorak`. Preview the keys and select **Add**.
3. Put your primary layout first using the arrows. Keep one to four layouts.
4. Choose **Switch layouts with**. Check whether the shortcut switches
   permanently or only while held. **None** removes the shortcut.
5. Choose **Save layouts**. To switch without changing the saved order, use
   the Keyboard Layout widget on your [bar](bar.md).

A custom keymap takes precedence over this list.
[Use a keymap file or change shortcut behavior](hyprland/keyboards.md)

## Editable per-device profiles

Keep your laptop keyboard on the global defaults while giving a second
keyboard its own layouts. For other device types, open
[Device profiles](hyprland/devices.md).

### Choose a keyboard

In **Input → Global → Keyboard**, select **Refresh** after connecting a
keyboard. Pick the exact name or a saved offline profile. Select **Edit
layouts…** or **Add profile…**. Devices can change names after reconnection,
especially when you have two of the same model.

### Customize one keyboard

- Turn off **Use global layouts and variants** to change its list.
- Turn off **Use global keyboard options** to choose a separate switching
  shortcut. Returning to global options replaces *all* local key remaps.
- Select **Update draft**, then **Back to devices → Save device settings**.
  Check that staging succeeded. Profiles take effect at your next sign-in.

## Save global changes

**Save & apply** includes both **Global** and **Gestures**. Test your device
afterward. Input has no timed rollback. **Discard draft** cancels unsaved
changes. **Reset to defaults** also clears every managed gesture if saved.
Device profiles and the separate layout editor have their own save actions.
