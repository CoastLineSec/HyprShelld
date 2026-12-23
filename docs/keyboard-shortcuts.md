# Keyboard shortcuts

[User guide](index.md) · [Hyprland](hyprland.md)

Try **Super+Space** to open [Search](launcher.md). Super is usually the
Windows key. These defaults apply once you're using the [managed Hyprland
configuration](displays.md#before-the-first-change-take-control). Starting the
shell alone leaves your existing bindings in place.

## Use the default shortcuts

| To… | Press |
| --- | --- |
| Focus a neighboring window | Super + arrow or H/J/K/L |
| Move the window instead | Add Shift to the focus shortcut |
| Focus another monitor | Super + Ctrl + Left/Right or H/J/K/L |
| Send a window to another monitor | Super + Ctrl + Shift + arrow or H/J/K/L |
| Maximize or restore | Super + F |
| Maximize without toggling | Super + Ctrl + F |
| Enter or leave fullscreen | Super + Shift + F |
| Switch between floating and tiled | Super + Shift + T |
| Group or ungroup | Super + W |
| Drag or resize | Super + left or right mouse button |
| Shrink or grow horizontally | Super + minus or equals |
| Shrink or grow vertically | Super + Shift + minus or equals |
| Switch workspace | Super + 1–9 |
| Send a window to another workspace | Super + Shift + 1–9 |
| Close a window | Super + Q |
| Toggle display power | Super + Shift + P |
| Exit Hyprland (save your work first) | Super + Shift + E |

Open **Settings → Input & devices → Shortcuts & Submaps** for the full list.
Terminal, volume and screenshot keys are unassigned by default.

[Add a binding or volume keys](hyprland/shortcut-editor.md) · [Build a keyboard mode](hyprland/submaps.md)

## Use the media keys

New managed profiles include Play/Pause, Pause, Previous, Next and Stop.
For older profiles choose **Shortcuts → Add media keys → Save Shortcuts**,
check for successful staging and sign in again. The button appears when
there are keys to add. It respects disabled and remapped bindings.

The keys control the selected media player even with the widget hidden.
With **Automatic**, Play/Pause can resume the last paused app when nothing
else is playing. The keys won't launch a player or control one while locked.

## Use the display brightness keys

New profiles include Brightness Up and Down. To add missing keys, choose
**Add brightness keys**, save and sign in again. Each press adjusts the
built-in panel by about five percentage points or one hardware step. Down
stops at the lowest nonzero level.

If one press consistently changes brightness twice, your laptop may
already handle these keys. Disable the two shortcuts and save. For external
monitors, see [Displays](displays.md).
