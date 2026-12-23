# Control window focus

[User guide](../index.md) · [Windows & Layout](../windows-layout.md)

## Choose what receives typing

In **Windows & Layout → Focus**, change **Pointer focus** from **Follow
pointer** to **Click to focus** if moving the mouse interrupts your typing.
For a lighter change, raise **Focus movement threshold**. The pointer must
travel farther than this amount before focus changes. A half-second pause
resets the distance.

**Follow pointer during drag and drop** can still move focus when dragging
items between apps. **Focus monitors under the pointer** separately controls
passive crossings between displays.

## Decide where focus goes next

- **Focus after closing** can prefer the next window, the one under the
  pointer or the most recently used window.
- For directional shortcuts, choose **Recent focus** or **Longest shared
  edge** for adjacent tiled windows. **Cycle group members first** keeps
  left and right inside a group until you reach its end.
- Disable **Continue across monitors** and enable **Stop directional focus
  at the edge** to stay on the current display at the edge.
- Leave **Honor application focus requests** off if you prefer an urgency
  indication. Check [Window Rules](../rules.md) if one app behaves differently.

Choose **Save & apply** and try the relevant movement or shortcut.

## Hide a terminal while its app runs

Window swallowing temporarily hides a parent window while its child is open.

1. Find the terminal's actual class with `hyprctl clients`.
2. Enable **Window swallowing → Swallow matching parent windows**.
3. Enter a full-match **Parent class pattern**, such as `^kitty$` if the
   class is `kitty`. Leave the field empty to suspend matching. Optionally
   exclude parent titles with a pattern like `.*Build.*`.
4. Save, then launch a new graphical application from the terminal.
   Close it to bring the terminal back.

Hyprland checks process ancestry. An app that opens through an unrelated
existing process may leave the terminal visible. Changing this setting
affects newly opened windows.

## When an app stops responding

With `hyprland-dialog` available, **Show unresponsive app dialogs** offers
**Wait** or **Terminate** after five missed responses by default. Try
**Wait** first if you have unsaved work. Adjust **Missed-response threshold**
from 1 to 20 checks if necessary.
