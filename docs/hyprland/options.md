# Use the option catalog

[User guide](../index.md) · [Hyprland](../hyprland.md)

The guided pages and the catalog share the same saved settings. Finish a
draft in one place before editing the same setting in the other.

## Find a specific key

1. Open **All Hyprland options** and choose a category below.
2. Enter a key such as `xwayland:force_zero_scaling` or words from its
   description. To start over, clear the search, module and level filters.
3. Review the current value, activation requirement and any caution label.
   A visible option can still be read-only.
4. Edit the value. Leave a text field to validate it. Choose **Changed** to
   see saved overrides and current edits. Other filters still narrow the list.
5. Check every edit before choosing **Save Category**. This saves the whole
   category, including hidden rows. Other categories retain their drafts until
   you close Settings.

| Category | What to look for |
| --- | --- |
| Appearance & Motion | Cursor, decoration and animation |
| Input & Gestures | Keyboard, pointer, touch devices and swipes |
| Windows & Layouts | Layout engines, groups, focus and layers |
| Shortcuts & Submaps | General binding behavior |
| System & Compatibility | Rendering, XWayland, OpenGL, quirks and diagnostics |
| Session & Security | Permission enforcement and ecosystem notices |

**Open Guided Page** takes you to the related editor without saving the draft.
Use [Shortcuts](../keyboard-shortcuts.md) for individual bindings and
[Permissions](../permissions.md) for ordered access rules.

## Edit a value

- **Override** replaces an inherited value with your own. **Reset** returns
  to the catalog default, which may inherit another setting.
- Enter the value alone, without a Lua statement. Use the range shown for
  each field. For a pair of numbers, check both axes.
- Catalog colors use `0xAARRGGBB` with alpha first. `0xFF00AAFF` is opaque
  cyan-blue. A gradient combines up to ten stops with an angle.
- Manage shared borders and spacing in [Appearance](../appearance.md).
  Changes to shared values can affect both windows and panels.

**Discard** restores the category's saved values. **Load Current** replaces
a conflicting draft with the newer saved settings. **Refresh** checks the
service again. It leaves pending activation alone.

## Check the session

HyprShelld Login selects `$XDG_CONFIG_HOME/hypr/hyprland.lua`, normally
`~/.config/hypr/hyprland.lua`. With an explicit startup path, use one
`--config` or `-c` followed by that exact absolute path. A different path,
duplicate flags, safe mode or `HYPRLAND_CONFIG` prevents session verification.

For 0.57.2 the service checks the clean `v0.57.2` release at
`11cbc6c577b84ffb1edf4df3fc5b6128c3ae6947`. This catalog covers 407
registered options. It allows editing 406 and excludes the intentional
crash trigger `debug:manual_crash`. The counts measure available controls.
They cannot tell you whether hardware or an app honors a setting.

### After an upgrade

Valid overrides carry forward. Review incompatible values on **All Hyprland
options**. HyprShelld keeps a copy and skips those values when generating Lua.
**Remove…** permanently deletes that saved copy after confirmation. The
previous managed generation remains available for recovery. An older
service cannot write a newer configuration.

| Older key | On 0.57.2 |
| --- | --- |
| `debug:invalidate_fp16` | Obsolete. Use `debug:invalidate_buffers`. |
| `misc:layers_hog_keyboard_focus` | Use `layers:layers_hog_keyboard_focus`. |
| `debug:fifo_pending_workaround` | Removed. Review any retained override. |

On 0.57.2 you can also edit tablet and touch output names, scroll points
and Scrolling column widths. The older catalog displays these four as
read-only.
