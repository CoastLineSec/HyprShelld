# Keyboard Layout on the bar

[User guide](../index.md) · [Bar](../bar.md)

## Switch keyboard layouts

In **Settings → Apps & accounts → Components → Bar Widgets**, choose **Add to Bar** for
**Keyboard Layout**. By default the widget follows Hyprland’s main keyboard.
To keep it on a specific keyboard, open **Settings → Desktop & panels → Widgets**,
choose **Configure…** beside Keyboard Layout and select the keyboard by name.
The appearance example uses the US layout and shows any enabled lock badges.
The text below the keyboard selector shows the last reported layout when
available. Use **Refresh** after connecting a new device. Choose **Follow main
keyboard** to return to automatic selection.

Use **Duplicate** to put two keyboards on the bar. Each copy starts with the
same settings. Configure the copy to choose its own device, display and lock
badges. **Remove…** deletes an extra copy after confirmation. **Keyboard
profiles** opens the [per-device settings](../input.md#customize-one-keyboard).

The tooltip and picker identify the keyboard. Switching affects that keyboard’s
active layout and leaves your saved layouts, variants and startup defaults
intact. Hyprland may make the switched keyboard the main one. Widgets set to
follow main will reflect that change.

If a selected keyboard goes offline, the widget clears its layout and lock
badges and waits for the same Hyprland name to return. It never falls back to
another keyboard. Names can change when identical devices reconnect in a
different order. Check the assignment after reconnecting them. Names that
Hyprland treats as commands, such as `all`, cannot be selected individually.

- Click to cycle through the layouts. The last one wraps to the first.
- Right-click or press and hold to open the picker. Select a layout by
  its code and variant, or use the arrow keys and **Enter**. **Escape**
  closes the picker. With only one layout, a click opens the picker too.
- Choose **Input settings**, then **Keyboard layouts…** on the Global tab to
  [add layouts, preview keys or set a switching shortcut](../input.md#change-keyboard-layout-or-use-an-xkb-keymap).
  If the keyboard is unavailable or has a custom keymap without selectable
  layouts, the picker still offers this shortcut. If the active keymap name
  disagrees with the compiled layout for the reported position, the widget
  shows a dash in place of the code and disables switching. The picker shows
  the active name.

Under **Settings → Desktop & panels → Widgets**, choose **Configure…** beside
Keyboard Layout. **Bar display** offers the layout code, the layout name,
a keyboard icon, or the icon and code together. On a side bar the text
stays upright, names shorten to codes and the icon sits above the code.
Repeated codes include their position in the list. For example, with
US, German and US Dvorak, the two US layouts read **US·1** and **US·3**.

Turn on **Show Caps Lock** or **Show Num Lock** to show an **A** or **1**
badge while that lock is on. Both options are off by default. The picker
shows both lock states regardless of the bar preferences. An unavailable
state means Hyprland did not report it. **Restore defaults** returns the
widget to **Follow main keyboard** and the layout code with both badges disabled.
