# Windows & Layout

[User guide](index.md) · [Settings basics](settings.md)

Open **Settings → Windows & Layout** to choose how windows tile, resize, snap,
group and receive focus. Use [Appearance](appearance.md) for window effects,
[Workspaces](workspaces.md) for workspace navigation and layout overrides, and
[Keyboard Shortcuts](keyboard-shortcuts.md) for the actions that move or group
windows. Group-bar color choices are separate from this page's geometry and
typography controls.

## Before you begin

These are managed choices, not a reading of every live value. Your
`user-custom.lua` loads last and can override them. If editing is unavailable,
read the status at the top and [Before managing Hyprland](getting-started.md#before-managing-hyprland).
Only the explicit takeover flow in **Displays** adopts the entrypoint.

1. Choose the layout or behavior below.
2. Edit its controls. Switching engine tabs only changes which controls you see.
3. Choose **Save & apply** at the bottom.
4. Read the status, then try the relevant window action. Many behavior choices
   affect the next action or new window rather than rearranging existing ones.

The whole page shares one draft; values are not saved automatically.
A disabled dependent control retains its value. To undo unsaved changes, use
**Discard draft**; **Reset to defaults** prepares a reset that still needs saving.

## Choose the default layout

**Default layout** selects the layout used when a workspace has no more
specific workspace rule:

- **Dwindle**, the default, recursively divides the available area;
- **Master** keeps a dominant window beside a stack;
- **Scrolling** arranges windows in a moving column strip; or
- **Monocle** gives one tiled window the complete available area.

The pinned preview tells an illustrative opening, settling and closing story
for each layout. It does not inspect, move or resize live windows, or simulate
detailed engine, spacing, group/group-bar, focus, fullscreen or swallowing
behavior. Use **Pause motion** or **Play motion** to control it.
Turning **Animations** off on Appearance stops the loop and leaves a stable
preview.

The **Dwindle**, **Master**, and **Scrolling** tabs farther down the page choose
which engine's settings are visible. They do not change **Default layout**.
Engine settings remain useful when a workspace rule selects that engine.

## Use fullscreen with pinned windows

**Allow pinned windows to go fullscreen** is off by default. When enabled, a
later fullscreen request can temporarily unpin a pinned window. Leaving
fullscreen restores that window's pinned state. Changing the setting does not
immediately unpin, fullscreen, or otherwise rearrange any window.

## Constrain a single tiled window

**Apply size rules to tiled windows** is off by default. When enabled, matching
Window Rule minimum and maximum sizes apply to tiled windows as well as
floating windows. A constrained tiled window is centered inside its assigned
tile without redistributing the surrounding layout. The maximum is ignored
while that window is fullscreen or maximized. Changing this value affects
later layout calculations; it does not resize a window immediately.

**Single-window aspect ratio** accepts a width and height from 0 through 1000.
Set both to 0, the default, to turn the constraint off. Set both above 0 to
choose a ratio such as 16 by 9. A draft with only one side set to 0 remains
editable so it can be repaired, but **Save & apply** stays unavailable until
both sides are 0 or both are positive.

The fields preserve valid decimal values. **Aspect-ratio tolerance** ranges
from 0 through 1 and defaults to 0.1; it leaves small differences alone until
the adjustment exceeds that share of the available area.

## Set floating-window and transition spacing

**Floating-window edge gaps** provides four signed-integer fields in the order
top, right, bottom, left. Positive values add space and negative values let a
floating window extend toward an edge. The default is 0 on every edge. The
fields form one value, so Reset and Save keep their order intact.

**Space between workspace slides** ranges from 0 through 100 layout pixels
and defaults to 0. It adds separation during workspace transitions and stacks
with ordinary outer gaps.

## Tune Dwindle

Open **Layout-specific behavior → Dwindle**. Start with the split ratio and
orientation if new windows are not landing where you expect.

| Control | Choices or range | Default |
| --- | --- | --- |
| New-window split ratio | 0.1–1.9; 1 gives equal halves | 1 |
| Choose split from pointer position | Use the pointer position inside the target to select direction | Off |
| Forced split direction | Automatic, Left or top, Right or bottom | Automatic |
| Split the active window | Prefer the active window over the hovered window | On |
| Split-ratio bias | Split direction or Current window | Split direction |
| Horizontal split threshold | 0.1–3; larger values require a wider container for a side-by-side split | 1 |
| Preserve split orientation | Keep the split direction as windows change | Off |
| Keep manual preselection | Keep a manually selected direction after the next window opens | Off |
| Pointer-aware resizing | Choose resize direction from pointer position | On |
| Precise drag placement | Use the exact drop position for a moved window | Off |
| Special-workspace scale | 0–1 | 1 |

Choosing splits from pointer position disables **Forced split direction**
without discarding its value. A preserved orientation and a persistent manual
preselection solve different problems: one keeps the layout's existing
divisions, the other retains your next-window direction choice. See
[Hyprland's Dwindle guide](https://wiki.hypr.land/configuring/layouts/dwindle-layout/)
for the layout concept; use its version selector for your installed release.

## Tune Master

Open **Layout-specific behavior → Master**. **Master-area share** controls the
dominant area; the remaining windows use the stack.

| Control | Choices or range | Default |
| --- | --- | --- |
| Master position | Left, Right, Top, Bottom or Center | Left |
| Master-area share | 0–1 | 0.55 |
| New-window role | Master, Stack or Inherit | Stack |
| Place near focused window | Normal placement, Before focused window or After focused window | Normal placement |
| Add to top of stack | Used when relative placement does not determine position | Off |
| Drop moved windows at pointer | Place a dragged window where released | On |
| Focus master after closing | Focus master after another window closes | Off |
| Split multiple masters | Allow smaller splits for additional masters | Off |
| Keep master placement when alone | Retain position and size with one tiled window | Off |
| Pointer-aware resizing | Choose resize direction from pointer position | On |
| Special-workspace scale | 0–1 | 1 |
| Windows before centered master | 0–10 stack windows needed before centering | 2 |
| Centered-master fallback | Left, Right, Top or Bottom | Left |
| Ignore reserved side edges | Let a centered layout use side areas reserved by shell surfaces | Off |

The final three controls are available only with **Master position → Center**.
Other positions preserve their values. **Ignore reserved side edges** being
off means the centered layout respects those reservations. See
[Hyprland's Master guide](https://wiki.hypr.land/configuring/layouts/master-layout/)
for the layout concept; current wiki options may differ from the installed release.

## Tune Scrolling

Open **Layout-specific behavior → Scrolling**. Choose column size first, then
how the view follows a focused column.

| Control | Choices or range | Default |
| --- | --- | --- |
| Scroll direction | Left, Right, Up or Down | Right |
| Default column width | 0.1–1 of the usable area | 0.5 |
| Fill one-column workspaces | Let a single column fill the area | On |
| Follow focused columns | Move the view for ordinary focus changes | On |
| Minimum visible share | 0–1; follow when less than this share is visible | 0.4 |
| Bring focused columns into view | Center or Fit the whole column | Fit |
| Wrap column focus | Continue between first and last columns | On |
| Wrap moved columns | Wrap a column moved beyond either end | On |
| Snap move gestures to columns | Settle on the nearest column grid | On |
| Move pointer after gestures | Move to the newly focused window | On |

**Minimum visible share** is available only while **Follow focused columns**
is on; turning it off preserves the threshold. These controls tune existing
actions. Add a gesture on [Input](input.md), or configure its action in
[Keyboard Shortcuts](keyboard-shortcuts.md). See
[Hyprland's Scrolling guide](https://wiki.hypr.land/configuring/layouts/scrolling-layout/)
for the layout concept and version-specific details.

On 0.57.2, open **Hyprland → Windows & Layouts** and select Scrolling.
Enter `scrolling:explicit_column_widths` as a comma-separated list from 0.05
to 1, for example `0.25, 0.5, 1`. The preview shows each preset relative to
the available width. These presets apply to column-resize actions. The
default column width is independent. Earlier catalogs show this list as
read-only.

## Control window groups

The **Window groups** card controls future grouping actions. Create or switch
actual groups with your configured shortcuts or Window Rules; changing a
preference here does not rearrange groups that already exist. Window rules and group
locks can still prevent an otherwise eligible window from joining a group,
except where the explicit lock-bypass choice applies.

Under **Joining and leaving**:

- **Automatically group new windows** adds eligible new windows to the focused
  unlocked group. It is on by default.
- **Place new members after the active window** inserts a window beside the
  active group member instead of at the end. It is on by default and also
  applies to windows added manually or by dragging, so it remains available
  when automatic grouping is off.
- **Focus windows moved out** keeps focus on a window after it leaves a group
  instead of focusing the group's remaining active window. It is on by default.
- **Join the destination's only group** is off by default. When enabled, a
  future move-to-workspace action adds the moved window to an unlocked group if
  the destination has one visible window and that window belongs to the group.
- **Let movement bypass group locks** is off by default. It lets supported
  move-into-group, move-out-of-group, and move-window-or-group actions bypass
  global and per-group locks. It does not unlock the group or bypass locks for
  every group operation.

Under **Dragging and merging**:

- **Drag windows into groups** can be Disabled, accept drops on a grouped
  window or its group bar (the default), or accept drops only on the group bar.
- **Merge dragged groups** allows an entire dragged group to join another
  group. It is on by default.
- **Merge groups through the group bar** permits that merge when the source is
  dropped on the target group bar. It is on by default and additionally
  requires **Merge dragged groups**.
- **Merge floating windows into tiled groups** permits a floating window
  dropped on a tiled group bar to join that group. It is off by default. For
  an individual ungrouped floating window, this does not require either
  group-merge switch.

Turning **Drag windows into groups** off makes its three dependent switches
unavailable without discarding their values. **Merge groups through the group
bar** and **Merge floating windows into tiled groups** additionally require
group bars to be shown. Group-bar choices take effect only while a group bar is
visible. The illustrative layout preview does not simulate any grouping
operation.

## Configure group bars

Group bars are Hyprland window decorations for grouped windows. The **Group
bars** card provides:

- **Show group bars**, on by default;
- **Hide one-member group bars**, off by default;
- **Switch members by scrolling**, on by default; and
- **Middle-click to close**, on by default.

Window decoration rules can still hide a group bar. Turning **Show group bars**
off makes the remaining group-bar controls unavailable without discarding their
draft values. It also makes the two group-bar-specific drop choices in
**Window groups** unavailable, while ordinary grouped-window drops and
**Merge dragged groups** remain editable.

### Arrange the decoration

The **Group-bar layout** card controls:

- **Stack members vertically**, off by default;
- **Title and background height**, 1 through 64 layout pixels, default 14;
- **Indicator height**, 1 through 64 layout pixels, default 3;
- **Indicator-to-title gap**, 0 through 64 layout pixels, default 0;
- **Space between horizontal members**, 0 through 20 layout pixels, default 2;
- **Gap from window or stacked rows**, 0 through 20 layout pixels, default 2;
- **Keep space above**, on by default;
- **Indicator corner radius**, 0 through 20 layout pixels, default 1;
- **Indicator corner power**, 2 through 10 in 0.1 steps, default 2; circular
  corners start at 2 and higher values make the curve progressively squarer;
- **Round only outer indicators**, on by default; and
- **Decoration priority**, 0 through 6, default 3. Hyprland evaluates
  higher-priority decorations first.

Horizontal member spacing is unavailable while members are stacked. **Keep
space above** is unavailable when the outer gap is 0. The indicator corner
power and edge-only choice are unavailable when the indicator radius is 0.
**Title and background height** is unavailable only when both titles and
gradient backgrounds are off. These states retain their draft values.

### Set title typography

**Show window titles** is on by default. When it is on, the **Group-bar
titles** card also provides:

- **Title font family**. Leave it empty, the default, to use Hyprland's global
  `misc:font_family` value. Settings preserves the family name exactly as
  entered, including case and spaces, but does not verify that it is installed;
- **Font size**, 2 through 64 layout pixels, default 8;
- **Active-title weight** and **Inactive-title weight**, both default 400.
  Their editable numeric fields accept 0 through 2,147,483,647; 400 is normal
  and 700 is bold;
- **Horizontal title padding**, 0 through 22 layout pixels, default 0; and
- **Vertical title offset**, -20 through 20 layout pixels, default 0. Positive
  values move the title upward.

Turning titles off makes those six typography choices unavailable without
discarding their values. The family field is deliberately a stored name rather
than an installed-font picker.

### Draw group-bar backgrounds

The **Group-bar backgrounds** card provides:

- **Blur group-bar surfaces**, off by default. It applies to member indicators
  and any drawn gradient backgrounds;
- **Draw gradient backgrounds**, off by default;
- **Background corner radius**, 0 through 20 layout pixels, default 2;
- **Background corner power**, 2 through 10 in 0.1 steps, default 2; and
- **Round only outer backgrounds**, on by default.

Background geometry is unavailable until gradient backgrounds are drawn. Its
power and edge-only choice additionally require a radius above 0, and dormant
values are preserved. These controls leave group-bar colors unchanged.

Use a real group to judge these changes after **Save & apply**. The illustration
does not render group bars: their appearance depends on membership/order,
focus/lock state, decoration rules, scale, titles, installed fonts and colors.

## Resize windows

The **Resize** card provides four choices:

- **Resize from borders and gaps** allows pointer drags in those areas to
  resize a window. It is off by default.
- **Border grab area** extends the draggable resize area by 0 to 100 layout
  pixels. The default is 15. It is available when border resizing is on.
- **Show resize cursor** changes the pointer icon over a draggable border. It
  is on by default and is available when border resizing is on.
- **Floating resize corner** can remain automatic, the default, or be fixed to
  the top-left, top-right, bottom-right, or bottom-left corner. It also applies
  to other floating-window resize paths, so it remains available when border
  resizing is off.

Turning border resizing off dims only its grab-area and cursor choices. Their
draft values are preserved.

## Snap floating windows

To snap windows by dragging, turn on **Snap floating windows** in **Snap**, then
choose **Save & apply** and move a floating window near a monitor edge or
another window. Snapping is off by default. Turning it on enables:

- **Overlap adjacent borders**, off by default, to leave only one border width
  between snapped windows;
- **Monitor snap distance**, 0 to 100 layout pixels with a default of 10;
- **Respect window gaps**, off by default, to keep configured gaps at the
  snapped position; and
- **Window snap distance**, 0 to 100 layout pixels with a default of 10.

Turning snapping off dims these four dependent controls without discarding
their values.

## Choose focus behavior

The **Focus** card provides:

- **Pointer focus**: Click to focus, Follow pointer (the default), Detached
  pointer focus, or Separate pointer focus.
- **Follow pointer during drag and drop**, on by default, uses Follow pointer
  only while a protocol drag-and-drop operation is active. It does not
  apply to dragging a window. The ordinary follow threshold and per-window
  no-follow behavior still apply. The choice becomes dormant—but remains
  saved—when ordinary Pointer focus already uses Follow pointer mode.
- **Focus movement threshold** accepts an exact plain decimal from 0 through
  1,000,000 logical pixels and defaults to 0. In effective Follow pointer mode,
  including the protocol drag-and-drop override, accumulated pointer movement
  must strictly exceed the threshold before a different hovered window can
  receive ordinary focus. A value of 0 therefore still requires positive
  movement. A gap of at least 0.5 seconds between movement events resets the
  accumulator. Explicit refocus bypasses the threshold, while a matching **No
  follow mouse** Window Rule still blocks ordinary pointer focus. The field is
  available when ordinary Follow pointer mode or the drag-and-drop override is
  enabled; otherwise its exact saved value remains dormant.
- **Focus monitors under the pointer**, on by default, moves monitor focus on
  passive pointer crossing. Turning it off does not block clicks, explicit
  refocus, or focus on a hovered window from selecting that monitor.
- **Refocus hovered windows**, on by default, and **Focus dead zone**, 0 to 300
  pixels with a default of 0. Both are available only in Follow pointer mode.
- **Focus after floating changes**: keep the current focus, follow the pointer
  for tiled/floating transitions (the default), or include all floating
  transitions.
- **Focus after closing**: the next window (the default), the window under the
  pointer, or the most recently used window.
- **Honor application focus requests**, off by default, lets an application
  activation focus its window and raise it when floating; the normal
  cursor-warp policy may also move the pointer. When disabled, activation still
  marks the window urgent. A matching Window Rule can override the global
  choice, while an activation-suppression rule or an unmapped window can still
  prevent focus and pointer movement.
- **Focus request under fullscreen or maximized** chooses what happens when a
  tiled window requests focus underneath another window in either mode: Keep
  current mode, Transfer current mode, or Exit current mode (the default).
  Floating-window requests bypass this choice and are raised over the current
  mode instead.
- **Keep fullscreen or maximized after closing**, off by default, transfers the
  closing focused window's internal mode to the chosen replacement. The next
  member of the same group inherits the mode regardless of this setting.
- **Choose directional targets by**: Recent focus (the default) chooses the
  most recently focused adjacent tiled candidate. Longest shared edge chooses
  the adjacent tiled candidate sharing the greatest edge length with the
  current tiled window. Floating-window directional targeting uses a separate
  vector-angle path and is not changed by this setting.
- **Cycle fullscreen windows**, off by default, lets directional focus from
  ordinary fullscreen cycle through windows that fullscreen otherwise blocks.
  Layout-managed fullscreen modes retain their own behavior.
- **Cycle group members first**, off by default, makes left and right
  directional focus switch members inside the current group before leaving it.
- **Continue across monitors**, on by default, lets directional focus or
  tiled-window movement continue to the next monitor in that direction when no
  target remains on the current monitor.
- **Focus through special workspaces**, off by default, lets focus pass to the
  ordinary workspace when the special workspace contains only floating windows.
- **Stop directional focus at the edge**, off by default, prevents fallback to
  another window when none lies in the requested direction.
- **Block modal parent interaction**, on by default, prevents interaction with
  a parent window while its modal dialog is open.

Changing Pointer focus preserves the refocus and dead-zone values while they
are unavailable. Reloading a changed movement threshold does not itself focus
a window or reset the current accumulator. Movement collected before the
reload remains, and the new threshold is used when a later movement event next
evaluates a different hovered window; a later event gap of at least 0.5 seconds
still resets that retained accumulation. These directional choices affect
later actions; changing them does not move or refocus a window immediately.
With **Continue across monitors** enabled, the next monitor in that direction is tried before
**Stop directional focus at the edge** ends the action.

## Swallow process-parent windows

Swallowing lets an application launched from a terminal temporarily take its
place, then brings the terminal back when the application closes. It matches
process ancestry, not merely similar titles or nearby windows.

1. Open the **Window swallowing** card and turn on **Swallow matching parent windows**.
2. Set **Parent class pattern** to the terminal's exact window class, or a
   full-match pattern such as `(kitty|org\.wezfurlong\.wezterm)` if those are the
   actual classes your terminals report.
3. Optionally set **Parent title exception** to exclude particular parent titles.
4. Choose **Save & apply**, then open a new child application from that parent.

Check the actual class with the read-only command `hyprctl clients` before
writing a pattern. Do not assume an application's display name is its class.

**Swallow matching parent windows** is off by default. When it is enabled, a
newly mapped window walks up to 25 entries in its process-parent chain and
considers mapped, input-accepting ancestor windows. **Parent class pattern** must be a
nonempty RE2 full-match pattern for an ancestor to qualify. An empty
class pattern, the default, deliberately leaves swallowing dormant even when
the switch is on.

**Parent title exception** is an optional RE2 full-match pattern. A candidate
whose current title matches it is excluded. Because both patterns are full
matches, use explicit `.*` terms when a substring match is intended. If more
than one ancestor remains, Hyprland prefers the most recently focused one and
otherwise uses the first candidate it found.

When a match is selected, Hyprland temporarily removes and hides that ancestor
while the child is mapped, then restores it when the child unmaps or closes.
Turning the feature off makes both pattern fields unavailable without
discarding their draft values. Clearing a pattern returns it to its empty
catalog default when saved; a nonempty invalid RE2 pattern is rejected before
the desired state is persisted. Reloading these values affects future window
mappings only. It does not retroactively swallow, unswallow, or otherwise
rearrange an existing pair.

## Handle unresponsive applications

**Show unresponsive app dialogs** is on by default. When Hyprland detects that
an application has stopped responding, the dialog offers **Wait** and
**Terminate** choices. This behavior is available only when Hyprland's
`hyprland-dialog` helper is installed and discoverable; enabling the setting
does not install or start that helper.

**Missed-response threshold** chooses how many missed checks are allowed before
Hyprland offers the dialog. It accepts 1 through 20 and defaults to 5. Turning
dialogs off makes the threshold unavailable without discarding its draft
value. Disabling dialogs stops later checks from opening a new dialog, but a
dialog that is already open may remain until the application responds or an
action is chosen.

## Draft, save, and recover

Every tab and card on this page shares one Windows & Layout draft.

| Action | Result |
| --- | --- |
| Discard draft | Restore the current loaded baseline without writing |
| Reset to defaults | Prepare the catalog defaults for this page; choose Save & apply to persist them |
| Save & apply | Save the valid draft while preserving settings owned by other pages, then apply reloadable changes and stage the rest |
| Load current settings | Explicitly discard a conflicted draft and load the newer saved configuration |

Default-valued overrides are removed when saved rather than redundantly pinned.
Reset does not edit `user-custom.lua`. Navigating away keeps the local draft;
the sidebar shows **Unsaved**. If another compositor page or client saves newer
settings, it changes to **Review** and your draft is preserved until you choose
**Load current settings**.

Saving and activation are separate. A successful save can remain pending if
Apply or next-sign-in staging fails. **Retry apply** uses that exact saved
whole-compositor revision, even if another page created it; it does not save
a new draft. If Settings reports that reloadable changes are verified and the
rest is staged for your next sign-in, the latter are not active in this session.
HyprShelld does not automatically restart Hyprland or sign you out.

**Restore last working configuration** opens a confirmation because it can
replace every pending compositor setting, not just this page. Cancel leaves
the configuration unchanged. See [recovery guidance](troubleshooting.md).
Display tests, synchronization-source changes, saves, retries and recovery
temporarily lock editing until settled.

## Troubleshooting

- **Choosing an engine tab did not change the layout:** use **Default layout**
  in the **Layout** card. An explicit Workspace Rule or custom Lua can still
  select a different layout for a workspace.
- **Saving did not regroup or swallow existing windows:** grouping choices
  affect later actions; swallowing applies only to newly mapped windows.
- **A group bar is missing:** check **Show group bars**, **Hide one-member group
  bars**, and matching decoration rules. A lone ungrouped window has no group
  bar to configure.
- **Titles use a different font:** check the installed font family. An empty
  family uses Hyprland's global font, not the shell's Manrope typography.
- **Pointer focus seems delayed:** check **Focus movement threshold**, **Focus
  dead zone**, the effective pointer mode and any **No follow mouse** rule.
  The threshold needs strictly greater movement, not equality.
- **A dependent option is disabled:** check its parent switch, engine position
  or group-bar visibility. Its value has not been erased.
- **Save is unavailable:** correct incomplete ratios, invalid numbers or RE2
  patterns, resolve a **Review** conflict, and finish any active display test.
  Use **Refresh** after a transient service problem; do not bypass an
  incompatible-catalog warning by editing managed state files.

Continue with [Workspaces](workspaces.md), [Rules](rules.md),
[Appearance](appearance.md), or the [user guide](index.md).
