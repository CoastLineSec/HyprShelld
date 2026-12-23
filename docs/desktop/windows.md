# Workspaces and the active window

[User guide](../index.md) · [Bar](../bar.md)

## Switch workspaces

Select an inactive workspace circle to switch to it. The current workspace is
a filled circle. Other workspaces use smaller hollow circles. Numbers appear
inside numbered workspaces and initials inside named ones by default. A
separate attention marker identifies a workspace needing attention.

Each display lists its numbered workspaces in numeric order, followed by named workspaces in alphabetical order. Persistent
empty workspaces are included. Special workspaces and invented empty places
are not. Workspaces appear, disappear, or move as Hyprland's state changes.

Renaming a workspace updates its label while the bar
continues to open the same workspace. Application icons for pinned windows
stay on the display where the windows appear.

To create persistent workspaces or change switching rules, use [Workspaces settings](../workspaces.md).

## Customize the workspace switcher

Open **Settings → Desktop & panels → Bar → Workspaces**. Each interaction saves for every bar.

| Control | What it changes | Default |
| --- | --- | --- |
| Show workspace identifiers | Numbers or named-workspace initials inside circles | On |
| Show workspace names | Full custom/named workspace labels beside circles. Ordinary numeric labels are not repeated | Off |
| Show application icons | Applications open on each workspace | Off |
| Maximum icons | One to five icons per workspace, followed by a `+N` overflow summary | 3 |
| Show occupied only | Hide empty workspaces, including persistent ones, while keeping the current workspace visible | Off |
| Scroll to switch | Off, normal, or reversed scrolling over the switcher | Off |

Show identifiers, names, both or neither. The current workspace always has a filled indicator. Older Numbers, Compact,
or Names preferences convert to equivalent switches without changing the
other preferences.

With application icons enabled, the current workspace represents windows
individually and emphasizes the active one. Select an icon there to bring that
window forward. On an inactive workspace, repeated applications are grouped
with a count. Selecting any icon switches to that workspace instead of targeting
a hidden window.

Scrolling moves among the real workspaces currently shown on the display.
It stops at either end and does not wrap around. **Maximum icons** is available
when application icons are shown.

The Workspaces card's **Reset** restores all defaults in the table immediately.
While saving, only this card is briefly unavailable. The core Bar cards remain
independent. Disabling Workspace Switcher in Components dims this card without
forgetting its values. Re-enable the component to edit it again.

## Show the active window

Open **Settings → Apps & accounts → Components → Bar Widgets** and choose **Add to Bar** for
**Active Window**. This optional widget shows the app icon, the app name and
the current window title. To move it or change its appearance, open
**Settings → Desktop & panels → Widgets** and select **Configure…** beside Active Window.

Use **Monitor scope** to decide which window the widget follows.

- **This monitor** is the default. Each display keeps the last focused window
  on its visible workspace. For example, a browser on one screen stays on
  that bar while you work in an editor on the other.
- **Global** follows the focused window across displays. With the editor
  focused, every bar showing that widget displays the editor.

The widget collapses when there is no matching visible window.
Turn off **Show window title** to hide document names and page titles in
the widget, its tooltip and its screen reader label. The preview in Settings
uses an example document.

On a horizontal bar, the default **Stacked** layout puts a smaller app name
above a larger title. Use **Emphasis** to make the app name larger or give
both lines equal size. **Stack alignment** offers left, center and right.
Choose **Horizontal** to put both on one line. You can hide the icon and
set **Maximum width** from 100 to 500 pixels. Hover to read truncated text.
Side bars keep the icon upright and show the app name and any enabled title
on hover.

### Control the displayed window

Right-click **Active Window** on a bar or frame. The menu acts on the
window shown by that widget, including when it belongs to another monitor.
If the widget switches to a different window, the menu closes.

- **Maximize** fills the available work area. **Restore** returns the
  window to its previous size. These controls require Hyprland or Wayland
  to identify that exact window.
- **Float** lets you position the window freely. **Tile** returns it to
  Hyprland’s tiling layout.
- **Move to workspace…** lists destinations on the window’s monitor first,
  followed by those on other monitors. Choose an existing workspace or
  **New workspace** to use the first free number. You stay on the current
  workspace.
- **Close window** asks the app to close just that window. The app may
  prompt you to save your work.

Use the arrow keys and **Enter** to choose an action. **Left** goes back
from the workspace list. **Escape** dismisses the menu.
