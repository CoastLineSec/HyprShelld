# Configure Hyprland

[User guide](index.md) · [Settings basics](settings.md)

Use HyprShelld Settings to arrange displays, tune window behavior, and maintain
your Hyprland Lua configuration. The guided pages explain common choices;
the **All Hyprland options** index provides categorized options and additional editors.
Both use the same saved configuration.

## Compositor compatibility

Settings supports discovery and managed Lua reloads on the **0.56** series
and the unmodified **0.57.2** release (tag `v0.57.2`, commit
`11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`). The compositor service selects a separate catalog for each
supported series. On 0.57.2 the catalog contains 407 registered options,
including 406 editable values. The intentional crash action stays unavailable.
On upgrade, valid overrides carry forward. Review incompatible values under
**Hyprland** before removing them. These values stay in the saved state and
are omitted from generated Lua. The previous generation remains available
for recovery. An older service cannot write a newer configuration.
This compatibility does not enable managed compositor restarts.

HyprShelld Login explicitly selects the normal
`$XDG_CONFIG_HOME/hypr/hyprland.lua` file, which defaults to
`~/.config/hypr/hyprland.lua`. Settings accepts a single `--config` or `-c`
with that exact absolute path as its next argument. An alternate path,
duplicate options, safe mode or `HYPRLAND_CONFIG` prevents the compositor
service from verifying the session.

## Before managing your configuration

Opening Settings does not take over Hyprland. Start with
[Before managing Hyprland](getting-started.md#before-managing-hyprland), then
review the explicit [take-control confirmation](displays.md#before-the-first-change-take-control).

Taking control replaces the Hyprland entrypoint; it does **not** import your
old settings. Keep your own backup and move only the Lua you intend to retain
to [user-custom.lua](custom-lua.md). Do not copy the entire old entrypoint
without checking for duplicate bindings, rules, or startup commands.

Shell preferences such as Bar, Searchd, Colors, and Wallpaper have their own
controls. They are not all compositor settings, and taking control of Hyprland
does not automatically enable every shell feature.

## Choose a page

Start with a guided page for a task, or open a category in **All Hyprland options** when
you know an upstream option's name.

| Task | Guided page or editor | Categorized options |
| --- | --- | --- |
| Borders, gaps, blur, shadows, opacity, cursor, motion | [Appearance](appearance.md) | **Appearance & Motion**: animations, decoration, cursor |
| Keyboard, pointer, touchpad, touch and gesture behavior | [Input](input.md) | **Input & Gestures**: input, gestures |
| Override one device | [Per-device Input](input.md#editable-per-device-profiles) | Dedicated **Per-device Input** editor |
| Tiling, focus, groups, snapping, resizing | [Windows & Layout](windows-layout.md) | **Windows & Layouts**: general, layout, Dwindle, Master, Scrolling, group |
| Connected-output arrangement and color settings | [Displays](displays.md) | Dedicated **Displays** page |
| Workspace behavior and assignments | [Workspaces](workspaces.md) | Dedicated **Workspaces** page; gesture options also in **Input & Gestures** |
| Keybindings and modal shortcut sets | [Shortcuts & Submaps](keyboard-shortcuts.md) | **Shortcuts & Submaps**: binding behavior; dedicated editor for the bindings themselves |
| Match individual windows or shell surfaces | [Rules](rules.md) | Dedicated **Rules** page |
| Rendering, XWayland, warnings, diagnostics, workarounds | [Advanced](advanced.md) | **System & Compatibility**: misc, render, XWayland, OpenGL, quirks, debug, experimental |
| Ecosystem notices and permission enforcement | [Permissions](permissions.md) | **Session & Security**: ecosystem |
| Startup environment variables | [Environment](environment.md) | Dedicated **Environment** editor |
| Allow, deny, or ask about sensitive requests | [Permissions](permissions.md) | Dedicated **Permissions** editor |

**Open Guided Page** in a catalog category opens its related task page; it
does not save the category draft. For session options, it opens Environment;
open Permissions separately when you want request rules.

## Find and edit an option

1. Open **All Hyprland options**, then the relevant category.
2. Search by an option path, such as `xwayland:force_zero_scaling`, or a word
   from its description. Module and level filters narrow the visible rows.
3. Read the description, activation requirement, and any **Caution**
   or **Danger** label before editing. A visible option is not a recommendation
   to enable it.
4. Change the value using its control. Finish typing and leave the field so
   its validation can run. Fix any error shown beside the value.
5. Review all changes in that category, then choose **Save Category** and read
   the resulting status.

The level menu offers **All levels**, **Common**, **Advanced**, **Expert**,
**External** and **Changed**. Selecting a filter leaves permissions intact.
Clear the search and filters if you cannot find an option.

**Save Category saves every changed writable value in that category**, including
rows hidden by the current filters. It does not save a different category's
draft. Switching categories retains drafts while Settings remains open; save
deliberately before closing the application.

### Value formats and inheritance

Booleans use switches, choices use menus, and number fields show their allowed
range. Some options use two-dimensional values, directional gaps, colors, or
gradients instead of a single number. Do not paste a whole Lua statement into
a value field.

The catalog's color fields use `0xAARRGGBB`: alpha first, then red, green, blue.
For example, `0xFF00AAFF` is an opaque blue-cyan. This is not the same text
format as every field in the shared [color picker](colors.md#shared-color-picker).
Gradient controls support up to ten color stops and an angle; follow the
validation shown by the row.

An inherited value follows the source displayed on its row. **Override** makes
it an explicit value; **Reset** returns that row to the catalog default, which
may itself be inherited. Neither action saves immediately.

For borders and gaps synchronized with the Bar, use the dedicated
[Appearance controls](appearance.md) to change synchronization or make a window
override. Do not try to bypass shared settings through a second catalog editor.

### Discard or resolve a conflict

**Discard** returns the category draft to its synchronized values. If a newer
saved configuration conflicts with your draft, **Load Current** replaces that
draft with current saved values. Review the warning before using either action.
**Refresh** requests current information; it is not an Apply action.

Editing the same values in a guided page and a catalog category can create a
conflict. Finish and save one draft before starting another view of those values.

## Know when a change takes effect

Saving and activation are separate steps. A successfully saved choice can
still need a retry or a new session before it takes effect.

| Status or change | What to do |
| --- | --- |
| Reloadable visual or behavior changes | Save, then wait for a verified reload. Check the real desktop behavior as well. |
| Saved for next sign-in / staged | Save your work and sign out and in normally when convenient. HyprShelld does not do this for you. |
| Bindings/submaps, device profiles, environment or permission rules | Expect next-sign-in staging, not an immediate replacement in the running session. |
| Startup-sensitive scalar option | Follow its activation label and final status; not every scalar option is live-reloadable. |
| Display layout | Use the [15-second Test/Keep/Revert workflow](displays.md#test-keep-or-revert-changes). |
| Apply or staging failed after saving | Read the error and use **Retry apply** when offered. Do not assume the save was undone. |

Reloadable changes can be applied while other changes wait for next sign-in.
Display tests are stricter: the complete saved configuration must be current
before a test starts. Later saves can replace an earlier staged configuration.

**Observed at startup** means the staged configuration was seen at startup;
it does not prove every hardware behavior or application response. A preview
is likewise not a live test, except for the explicitly timed Displays workflow.

## Limits and custom configuration

The catalog describes supported configuration, not an arbitrary Lua editor:

- `debug:manual_crash` is deliberately not offered as a Settings action.
- On 0.57.2, use `debug:invalidate_buffers` in place of the obsolete
  `debug:invalidate_fp16` and `layers:layers_hog_keyboard_focus` in place
  of the deprecated `misc` name. The older `debug:fifo_pending_workaround`
  is absent on 0.57.2. Any saved override is kept for review.
- On 0.57.2, **Input** lets you select a connected display or enter a saved
  connector name for a tablet or touch device. Custom scroll points show
  the speed curve. **Windows** previews Scrolling column width presets.
  These four controls remain read-only on the earlier catalog.
- Choose **Changed** in the level filter to see saved overrides and current
  edits in this category. Other filters still narrow the results.
- Animation curve editing changes existing curves; it is not a curve
  add/remove/rename editor. See [Appearance](appearance.md).
- Environment publication through UWSM is not available in the Environment
  editor. Use only its supported Hyprland-startup scope.
- Some compatibility options remain in Hyprland's catalog without useful
  behavior in this runtime. See [compatibility values](advanced.md#preserved-compatibility-values).

Use [Custom Lua](custom-lua.md) for configuration outside the editors, such as
your own callbacks or startup commands. HyprShelld does not import it into the
UI, and it can override managed values or execute commands. The individual
guides identify additional limits in shortcuts, device choices, and rules.

## When editing is unavailable

Read the banner first. An unmanaged or read-only configuration, changed
entrypoint, active display test, conflicting draft, or pending shared visual
update can prevent saving. Wait for a running operation to finish; do not
delete generated files or edit the service's saved JSON to unlock controls.

**Restore last working configuration** is a whole-compositor recovery, not
Undo for the current page. It can replace pending settings across categories
and does not restore your pre-takeover entrypoint or rewrite `user-custom.lua`.
See [Troubleshooting](troubleshooting.md#configuration-recovery-messages) and
[configuration locations](displays.md#configuration-locations).
