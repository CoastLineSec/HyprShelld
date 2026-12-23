# Controls, fonts and Hyprland dialogs

[User guide](../index.md) · [Appearance](../appearance.md)

Simple uses gentle fades and a round slider handle. Fluid adds a wider handle,
tinted menus and a slight spring as dialogs open. Structured uses a ring on
sliders, accent lines and quicker transitions. Precise adds scale marks where
space allows and responds immediately. Dragging a slider always follows the
pointer. Closing a dialog takes effect immediately in every style.

Turn off **Animations** in **Appearance** and save the change to skip these
control transitions. Settings, Calendard and bar popouts also skip them when Qt reports
a preference for reduced motion. In a search field, use the clear button or press **Esc**
to empty a query without leaving the field.

Try **Settings → System → Time → Hour format** to see how the same choice can appear
as two adjoining buttons, a menu or radio buttons. Narrow controls use a menu
when both labels would not fit.

**Reset** restores Simple. Your colors, light or dark mode, fonts and desktop
layout stay the same. Other applications and the separate native lock and
login screens keep their own controls. Fluid works without a compositor plugin.

If saving fails, the previous style stays selected. If the settings service
disconnects, open windows keep their last confirmed style until it reconnects.

## Navigate Settings with the keyboard

Use **Tab** and **Shift+Tab** to move between controls. Long pages scroll
to bring the focused control into view. In **Control style**, **Color mode**
and the appearance schedule, Tab enters the group at the selected option.
Use the arrow keys to choose an available option. The outline follows keyboard
focus. The check mark identifies the saved choice while a change is pending.

Use **Up** or **Down** on a numeric stepper to adjust its value. In an
editable stepper, type a value and press **Enter** to confirm it. Changing
the control style keeps the current edit in place.

When Qt reports a high-contrast preference, Settings and the bar strengthen
control outlines and use solid surfaces in place of reflective highlights. The
selected style and saved color palette stay in place.

## Hyprland dialogs

On Hyprland, the share picker and [authentication prompts](portals.md#check-graphical-authentication)
automatically follow **Settings → Appearance**. Choose a control style,
[colors](../colors.md), a font family or an icon theme there. Scheduled mode
changes and new wallpaper palettes reach [Hyprtoolkit](https://wiki.hypr.land/hypr-ecosystem/user/hyprtoolkit/)
apps even when Settings is closed. Unsaved color previews stay in Settings.

The style sets the corners of fields and buttons. The Polkit window itself
uses the [normal window corners](window-borders.md#match-window-borders-and-spacing-to-the-shell),
including any window border override. Personal Hyprland rules still apply.
Hyprtoolkit uses a single text color on several surfaces, so a dialog may
adjust a shade for readability. GTK file choosers, the region outline and
other authentication agents use their own controls.

To check a change, open [Test sharing](portals.md#check-screen-sharing-and-capture)
and cancel the picker. On first login the shell allows up to one second for
the theme file to appear before checking for an authentication agent. If the
file arrives later, a running app may need to reopen or wait until the next
login. HyprShelld leaves existing agents running.

## Keep or restore personal dialog settings

HyprShelld creates `$XDG_CONFIG_HOME/hypr/hyprtoolkit.conf` (normally
`~/.config/hypr/hyprtoolkit.conf`) when missing. It updates only its marked
section. If you already have a personal file, HyprShelld leaves it alone.

- To use the shell theme with an existing file, open **Settings → Appearance →
  Personal Hyprtoolkit settings**. Choose **Review changes**, then **Use shell
  appearance**. Your original lines stay in the file. Review again if the file
  or saved theme changes.
- **Restore personal settings** removes the managed section and keeps your
  other lines. Your personal file stays independent through future changes.
- If you edit the marked section by hand, updates stop to protect your work.
  Back up the file, restore the intact section or remove it including both
  markers, then choose **Refresh**. Leave the file in place to keep personal
  control. Deleting the file allows automatic creation again.
- **Apply again** retries a pending update. HyprShelld skips linked files,
  linked `hypr` directories and files over 256 KiB.

## Shared fonts and icons

In **Typography & icons**, choose a system-installed font family and icon theme,
then select **Save typography and icons**. These choices update HyprShelld
and managed Hyprtoolkit dialogs. They also apply to the next lock screen
and the personal login appearance draft. **Use desktop defaults**
changes the draft. Save it to apply. **Discard** restores the saved choices.

If a selected font or icon theme is no longer installed, the desktop default
is used without deleting your preference. If another Settings window changes
the same preferences, **Load saved** lets you explicitly discard your draft.
See [Lock & Login](../lock-login.md) for the distinction between a saved appearance
and an installed login screen.

## Accessibility links

Below **Typography & icons**, use **Accessibility** to open **Colors**,
**Display scale**, **Animations** or **Keyboard shortcuts**. Scaling changes
both text and controls on the selected display. **Animations** opens the
Hyprland motion settings. Selecting a link leaves your preferences unchanged.
