# Group windows like tabs

[User guide](../index.md) · [Windows & Layout](../windows-layout.md)

With the default [shortcuts](../keyboard-shortcuts.md), focus a window and
press **Super+W** to toggle a group. Open another window while that group
has focus. Eligible windows normally join the unlocked group beside its
active member. Scroll the group bar to switch members. **Middle-click
closes a member** by default.

## Decide how windows join

Open **Windows & Layout → Window groups**.

- Turn off **Automatically group new windows** for manual grouping.
  **Place new members after the active window** still controls insertion
  when dragging a window in.
- To avoid unexpected joins, restrict **Drag windows into groups** to
  the group bar. Enable **Merge dragged groups** to combine whole groups,
  and **Merge groups through the group bar** to allow that drop target.
- **Merge floating windows into tiled groups** allows a floating window
  dropped on a tiled group's bar to join. It's off initially.
- **Join the destination's only group** affects future workspace moves
  when that workspace has one visible window belonging to an unlocked group.

## Make titles easier to read

1. Enable **Show group bars** and **Show window titles**. For many long
   titles try **Stack members vertically**.
2. In **Group-bar titles**, leave the font family blank for Hyprland's
   default or enter an installed family. Try 700 for active titles and
   400 for inactive titles.
3. Increase **Title and background height** if text feels cramped.
   A positive **Vertical title offset** moves text upward.
4. To round backgrounds, enable **Draw gradient backgrounds** and set a
   radius above zero. Indicator corners have their own settings.
5. Choose **Save & apply**. Compare active and inactive members in a real
   group. The layout preview only illustrates the tiling arrangement.

If the bar disappears, check **Hide one-member group bars** and any
[Window Rule](../rules.md) that disables decorations. Turning off bars
also disables bar-specific drop targets while preserving those settings.
