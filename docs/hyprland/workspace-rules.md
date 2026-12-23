# Keep a workspace on one display

[User guide](../index.md) · [Workspaces](../workspaces.md)

Give workspace 3 a permanent home on a second monitor and use a different
tiling layout there. To put your browser there automatically too, pair this
with a [Window Rule](../rules.md).

## Create a Workspace Rule

1. Check the connector name in [Displays](../displays.md). Open **Workspaces
   → Workspace Rules → Add workspace rule**.
2. Choose **Numeric** and enter `3`. Under **Output assignment** choose
   **Output name** and enter your connector, for example `DP-1`.
3. Enable **Persistent workspace** to keep it available when empty. Optionally
   make it the default for the assigned output.
4. Choose **Master** from **Workspace layout**. The example shows the
   arrangement with your draft border, rounding and shadow choices.
5. Turn on **Rule enabled**, choose **Done**, then **Save & apply**.
   Switch to workspace 3 and open a couple of windows to try it.

You can also select **Output description** and enter the exact description
without `desc:`. Leave **Any output** selected for a layout-only change.

## Choose an exact target

| Kind | Enter | Result |
| --- | --- | --- |
| Numeric | `3` | `3` |
| Named | `work` | `name:work` |
| Unnamed special workspace | Leave unnamed | `special` |
| Named special workspace | `scratchpad` | `special:scratchpad` |

Numeric IDs run from 1 to 2147483647 with no leading zeros. Names can
contain up to 128 ASCII letters, digits, underscores, dots or hyphens.
Begin with a letter, digit or underscore. Named `3` and numeric `3` are
different workspaces.

## Change gaps or orientation

Select only the overrides you want. Enter gaps in top, right, bottom, left
order. Use **Layout engine details** for Master orientation or Scrolling
direction. Clear an override's checkbox to inherit the [global layout
settings](../windows-layout.md). A checked switch with **Value** off explicitly
turns the feature off.

## If saving fails

Complete every target, including disabled rules. Each target is allowed
once across the list of up to 1,024 rules. To pause a rule, turn off **Rule
enabled** and save. Maximized windows have a separate shell rule that
removes outer gaps. Resetting workspace rules leaves that behavior intact.
