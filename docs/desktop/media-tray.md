# Media controls and the system tray

[User guide](../index.md) · [Bar](../bar.md)

## Control media playback

Start a song or video in an app that supports MPRIS, the Linux desktop media
interface. On the default bar, **Media Player** appears after Workspaces.
Select it to see the track, artist, album and player. Use the buttons to
pause, resume or change tracks. Drag the position slider or focus it and use
the arrow keys to seek. Controls depend on the app. A live stream without a
known duration has no position slider.

**Automatic** follows a playing app, then a paused one. To control a specific
app while several are open, select it in the player menu. Select
**Automatic** to switch back. If the chosen app closes, the widget returns
to automatic selection. The choice is shared across displays until you lock
the session or restart the bar service.

The [media keys](../keyboard-shortcuts.md#use-the-media-keys) control the same
player, even in fullscreen or with the widget disabled. An unsupported
command leaves other players alone.

### Customize Media Player

Open **Settings → Desktop & panels → Widgets** and choose **Configure…** beside
**Media Player**. If it is missing, enable it in **Settings → Apps & accounts → Components →
Bar Widgets**. Use **Add to Bar** if the widget has no placement.

- **Bar display** offers an icon, the track title, or the artist and title.
  Side bars keep the icon or artwork upright. Hover for the track details.
- **Maximum width** limits the text and icon together to 100–400 pixels
  on horizontal bars. The default is 220 pixels.
- **Show artwork** uses local or embedded covers from the player. A music
  note appears when the cover is missing, unsupported or available only
  from a website. The shell does not download covers.
- **Hide when inactive** is on by default. Paused tracks stay visible.
  Turn it off to keep the player button available when playback stops.

Settings uses a sample track for the preview. Choose **Save** to apply your
preferences. To undo customizations, choose **Restore defaults**, then **Save**.

## Use the system tray

Apps that publish a status icon appear together in the tray. With no icons, the
tray takes up no space. The tray starts enabled on new and unchanged default
bars. If you customized your bar before upgrading, enable **System Tray**
under **Settings → Apps & accounts → Components → Bar Widgets**, then choose its position in
**Settings → Desktop & panels → Widgets**. The preview shows sample icons.

Hover over an icon for details. A dot means the app needs attention. Click
to use the app's primary action or right-click to open its menu. Some apps
open a menu on either click. An app that provides its own context menu
controls how that menu opens and closes.

Click the chevron to see extra icons in a single scrollable row or column.
While a shell menu has keyboard focus, use the arrow keys to move between
actions and submenus, Enter to select and Escape to dismiss. The back button
returns to the extra icons. The shell closes the panel when you lock your
session.

### Organize tray icons

Drag an icon along the bar or within the popout to change its position.
**Hold the right mouse button** on an icon to organize it, even if the app
opens its own menu. Shell menus also offer **Organize icon…**.

- **Hide in overflow** moves an icon behind the chevron. Its app keeps running.
- **Show on bar** makes it eligible for its saved position again. If that
  position is past the visible limit, use **Show first** to bring it to the front.
- **Move earlier** and **Move later** change the order without dragging.
  With an icon focused in the popout, use Ctrl and the arrow keys along the
  row or column. Shift + Menu opens the same organizer.

All displays share the order and hidden list. The shell remembers app IDs
across restarts. Icons that share an ID move and hide together, but clicking
an icon still acts on that particular instance. If an app closes during a
drag or another display saves a new order, start the drag again.

### Customize the system tray

Open **Settings → Desktop & panels → System tray** or choose **Configure** for System Tray
in **Widget order**. The preview uses sample apps.

- **Visible icons** defaults to **Auto**, which shows up to 10 icons when
  space allows. Choose a limit from 1 to 20. **Icon spacing** ranges from
  0 to 20 pixels and starts at 8.
- **Show extra icons** defaults to **In a popout**. Choose **On the bar**
  to expand in place. Scroll to see more icons, then click the chevron to
  collapse. A narrow bar that only fits the chevron still opens a popout.
- **Icon color** starts at **Original**. Choose **Monochrome** or use the
  theme's **Primary** or **Secondary** color and adjust **Tint strength**.
- Under **Hidden apps**, choose **Restore** even if the app is closed.
  **Reset system tray** restores the default appearance and preserves widget
  placement. If you have a saved order or hidden apps, it asks before
  clearing those lists.

Disabling the widget removes it from the bar and leaves the apps running.
