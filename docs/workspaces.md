# Workspaces

[User guide](index.md) · [Settings basics](settings.md)

Use **Settings → Workspaces** to choose how workspaces switch, where the pointer
goes, how workspace swipes feel, and which displays and layouts particular
workspaces use. The **Behavior** and **Workspace Rules** tabs share one draft;
changing tabs does not save or discard it.

For the workspace switcher's labels, icons, and scrolling behavior, use
[Bar → Workspaces](bar.md#customize-the-workspace-switcher) instead. To send an
application to a workspace, create a
[Window Rule](rules.md#place-an-application-on-a-workspace).

These controls require [managed Hyprland configuration](displays.md). If the
page is unmanaged, select **Review takeover in Displays** and read the warning
before proceeding. There is no simulated workspace preview: the result depends
on your actual windows, outputs, and input devices. Custom
`user-custom.lua` loads after the managed configuration and can override it.

## Choose workspace behavior

Open **Behavior → Workspace behavior**:

| Setting | Default | What it changes |
| --- | --- | --- |
| **Wrap slide direction at the ends** | Off | Reverses the visual slide direction when switching between the first and last workspace. |
| **Close empty special workspaces** | On | Hides a special workspace after its last window leaves. |

A special workspace is a separate, toggleable workspace often used as a
scratchpad. These controls do not create shortcuts for opening one; use
[Shortcuts & Submaps](keyboard-shortcuts.md) for bindings.

## Control switching and history

In **Switching history**, the following controls are off by default:

- **Keep workspace cycle history** keeps previous-workspace links after a
  cycle, allowing repeated cycling through recently visited workspaces.
- **Hide special workspace after a change** hides the monitor's active
  special workspace when changing workspaces or moving the active workspace
  to another output.
- **Switch back from the current workspace** makes a workspace command aimed
  at the already focused workspace return to the previous workspace instead.

**Cross-output pointer target** applies when a workspace change moves focus
to another output. Choose **Workspace center** or **Last active window**
(the default). This is separate from the pointer placement modes below.

## Place the pointer after workspace changes

In **Pointer placement**, **After changing workspace** and **When toggling a
special workspace** each offer:

| Mode | Result |
| --- | --- |
| **Disabled** (default) | Does not request this additional pointer movement. |
| **Enabled** | Moves to the workspace's last-focused window unless `cursor:no_warps` blocks the move. |
| **Force** | Requests the same move while bypassing `cursor:no_warps`. |

The independent `cursor:persistent_warps` setting decides whether the target
is the remembered position within that window or its center. Configure both
cursor settings under **Input → Global → Cursor placement**; Workspaces does
not change them. Disabling one placement mode does not erase or disable the
other. An empty workspace has no last-focused window to target.

## Track an application's initial workspace

In **Application placement**, **Track launch workspace** controls whether a
launch associated with a workspace opens there after you switch elsewhere:

- **Disabled** turns tracking off.
- **First window** (default) tracks the first window from the launch.
- **Window and children** extends tracking to its child processes.

**First-window timeout** is available only in **First window** mode. It
accepts 1–3600 seconds and defaults to 10. Changing modes retains that value;
child-process tracking does not use this timeout. This is launch tracking,
not an application-to-workspace assignment rule for every launch path.

## Tune workspace swipes

First create a workspace swipe under [Input → Gestures](input.md#gestures).
The **Workspace swipe** card tunes an existing touchpad gesture; changing
these values does not create one.

| Setting | Default | Range or behavior |
| --- | --- | --- |
| **Swipe distance** | 300 pixels | 0–2000 pixels of travel for a complete swipe. |
| **Completion threshold** | 0.5 | 0–1, in 0.05 steps; the fraction of distance needed to finish. |
| **Force-change speed** | 30 | 0–200; a faster swipe can complete below the distance threshold. Set 0 to disable speed forcing. |
| **Create a workspace at the end** | On | A forward swipe beyond the last existing workspace may create the next one. |
| **Lock swipe direction** | On | Prevents reversal after the direction-lock distance. |
| **Direction-lock distance** | 10 pixels | 0–200 pixels; editable while direction lock is on. |
| **Continue across workspaces** | Off | One continuous swipe can cross more than one neighboring workspace. |
| **Invert touchpad direction** | On | Reverses the touchpad workspace direction. |
| **Use adjacent workspace numbers** | Off | Uses adjacent valid workspace identifiers instead of only existing workspaces on this monitor. |

Turning off **Lock swipe direction** retains its distance. If short, fast
swipes complete unexpectedly, check **Force-change speed** as well as the
completion threshold; they are independent ways to complete a swipe.

**Touchscreen edge swipe** is different: it enables Hyprland's own touchscreen
edge-swipe path, without a separate touchpad binding. It defaults off.
**Invert touchscreen direction** also defaults off and is editable only while
the touchscreen switch is on; disabling the switch retains the inversion choice.

## Create a Workspace Rule

A Workspace Rule gives a workspace its own display assignment, layout, or
visual preferences. It does not launch an application or move all applications
there automatically.

1. Open **Workspace Rules → Add workspace rule**.
2. Choose **Workspace kind**, then enter its number or name where requested.
3. Configure **Assignment and behavior** and any optional overrides.
4. Turn on **Rule enabled** when the target is ready.
5. Select **Done** or **Back to rules**, then **Save & apply**.

**Done** only returns to the list. A new rule starts disabled, with no target,
output assignment, layout override, persistence, or default-output selection.
Complete its target even if you intend to save it disabled.

### Choose an exact target

| Workspace kind | What to enter | Managed selector |
| --- | --- | --- |
| **Numeric** | A number from 1 to 2147483647, such as `3` | `3` |
| **Named** | A name such as `work` | `name:work` |
| **Unnamed special workspace** | No name field | `special` |
| **Named special workspace** | A name such as `scratchpad` | `special:scratchpad` |

**Unnamed special workspace** selects only `special`, not every named
special workspace. Use **Named special workspace** for each named scratchpad.

Enter numeric IDs without leading zeros. Enter names without the `name:` or
`special:` prefix; the kind selector adds it. Names may contain ASCII letters,
digits, underscores, dots, and hyphens,
must start with a letter, digit, or underscore, and may be up to 128 characters.
Spaces and pattern expressions are not accepted here. **Named** with `3` is
the named workspace `name:3`, not numeric workspace `3`.

Each exact target can appear only once, including disabled records. The list
accepts up to 1024 user rules. Changing a target or moving a rule preserves
its internal identity automatically.

### Assign a display and layout

**Output assignment** offers **Any output**, **Output name**, or **Output
description**. Enter the actual connector name, such as `DP-1`, or the exact
description from [Displays](displays.md). Do not paste `desc:` into the
description field; the editor adds it. An output name is limited to 128
characters and a description to 256. Relative targets such as `+1` and
`current` are not supported for Workspace Rule assignments.

- **Persistent workspace** keeps the workspace available when empty.
- **Default workspace for the assigned output** selects its default output
  workspace; it needs an output assignment to have an effect.
- **Workspace layout** can keep **Use global layout**, or select **Dwindle**,
  **Master**, **Scrolling**, or **Monocle**. The global layout is configured in
  [Windows & Layout](windows-layout.md).

For example, to keep workspace 3 on a particular display using Master:
select **Numeric**, enter `3`, select **Output name** and your actual connector,
enable **Persistent workspace**, select **Master**, then enable and save the
rule. This assigns the workspace; a separate Window Rule is needed to send
an application there.

## Add typed workspace overrides

Select an override's checkbox to include it. Clear the checkbox to inherit
the normal behavior again. For a Boolean override, an included **Value** set
to Off is explicit `false`, not the same as omitting the override.

| Card | Available overrides |
| --- | --- |
| **Workspace spacing** | **Inner gaps**, **Outer gaps**, **Floating-window gaps**, **Border size**. |
| **Workspace appearance** | **Disable borders**, **Disable rounding**, **Decorations**, **Disable shadows**. |
| **Name, motion, and layout details** | **Default workspace name**, **Workspace animation**, **Layout engine details**. |

Gaps have four separate signed values in **top, right, bottom, left** order.
These fields and **Border size** accept whole numbers from
−9007199254740991 to 9007199254740991. Use ordinary decimal notation, such as
`0`, `12`, or `-1`, without a plus sign, leading zeros, `-0`, fractions,
exponents, or surrounding spaces. These are accepted storage bounds, not a
recommendation to use extreme window geometry.

**Default workspace name** sets the name used when the workspace is created;
it accepts up to 256 characters and may be empty. It is separate from the
target selector.

**Workspace animation** offers the default style, **Fade**, **Slide**,
**Vertical slide**, **Slide and fade**, and **Vertical slide and fade**.
Slide styles can specify a direction and a distance from 0 to 100 percent.
This selects a style, not a new animation curve or global enablement; see
[Appearance](appearance.md).

**Layout engine details** optionally sets Master orientation (**Left**,
**Right**, **Top**, **Bottom**, or **Center**) and Scrolling direction
(**Left**, **Right**, **Up**, or **Down**). Each has a separate include choice;
it matters when the workspace uses that layout.

When you pick a layout, the example shows its window arrangement with the
draft border, rounding and shadow choices. Direction, orientation and exact
gaps depend on the layout running on the display.

### Edit, disable, reorder, or remove a rule

Use **Edit** to reopen a saved rule, **Move up** or **Move down** to change its
ordered position, or **Remove** to remove it from the draft. The editor also
offers **Remove from draft**. Turn **Rule enabled** off to keep a complete
rule in its saved position without activating its effects.

None of these actions saves immediately. **Discard draft** can restore the
saved list before you submit. **Reset to defaults** resets the behavior values
and clears the entire user-rule list, not just the selected rule.

HyprShelld keeps its maximized-window spacing integration separate from user
rules. It removes outer gaps for the maximized workspace and is not shown,
editable, reorderable, or removable here. A user-rule reset leaves it intact;
it does not replace your selected global or workspace layout. See
[Bar spacing](bar.md#customize-shared-spacing) for the associated shell behavior.

## Draft, save, and recover

**Behavior** and **Workspace Rules** save together. **Save & apply** first
validates and saves both parts, preserving other compositor settings. It then
attempts to activate reloadable changes. If other saved changes require a new
session, it prepares those for the next normal sign-in instead of restarting
Hyprland. Read the status: a saved or staged configuration is not a claim that
every setting is already active. [Settings basics](settings.md#save-changes)
explains verified reload, staging, and startup observation.

**Discard draft** returns both tabs to their saved values without a write.
**Reset to defaults** only prepares the defaults and empty user-rule list;
you still need to save. Navigation preserves the draft, but do not rely on it
surviving closing Settings.

The sidebar shows **Unsaved** for local changes and **Review** if another
compositor page or Settings window saves a newer configuration. The draft is
kept for review; **Load current settings** explicitly discards it and loads
the new saved values. A conflict is not merged automatically.

If saving succeeds but activation fails, **Retry apply** retries the saved
configuration, including changes from other compositor pages. **Restore last
working configuration** is broader: its confirmation can replace all pending
compositor settings, not only Workspaces. Read
[configuration recovery](troubleshooting.md#configuration-recovery-messages)
before confirming.

### When the result is not what you expected

- **Save is unavailable:** finish or remove every incomplete rule, check for
  duplicate targets, and correct marked fields even in disabled records.
- **The page is read-only:** read its status, finish any display test, and use
  **Refresh** after a service or configuration error is resolved. Refresh is
  not permission to overwrite a conflicting draft.
- **A touchpad swipe does nothing:** create the gesture in Input; swipe tuning
  alone does not bind it.
- **A pointer does not move:** check the relevant placement mode, whether the
  workspace has a last-focused window, and Input's cursor-warp controls.
- **A rule seems ignored:** check **Rule enabled**, the exact workspace kind
  and output identity, activation status, and custom Lua overrides. Special
  workspace names and numeric-looking names are distinct targets.

## Related guides

[Bar](bar.md) · [Input](input.md) · [Windows & Layout](windows-layout.md) ·
[Window and Layer Rules](rules.md) · [Displays](displays.md)

For additional compositor background, see the official
[Hyprland Workspace Rules guide](https://wiki.hypr.land/configuring/core/rules/workspace-rules/).
Its default view tracks latest git; select your Hyprland version before using
upstream examples. HyprShelld's editor uses a bounded supported subset: it does
not accept arbitrary workspace-selector expressions, `on_created_empty`
commands, or plugin-specific layout options.
