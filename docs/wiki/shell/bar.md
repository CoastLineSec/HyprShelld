# Dash Panel

[Back to Shell](index.md) · [Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell creates runtime instances of its primary Dash Panel on the
monitors selected by its configuration. All monitors are selected by default.
The panel has fixed top placement and a fixed current layout.

## Layout

The bar has three stable regions:

- The left region shows the active workspace assigned to the bar's monitor.
  It displays the workspace ID and adds the workspace name when the name is
  useful and differs from the numeric ID.
- The center region shows local date and time using the current locale. Its
  structure is abbreviated weekday, month and day, a centered dot, then hour
  and minute. Seconds are not displayed.
- The right region is structurally present but empty. It does not show
  placeholder system information.

The clock is centered relative to the full bar width. Long workspace text is
ellipsized and side content shrinks before the center so it cannot displace
the clock from true center.

The workspace item is read-only. It does not switch workspaces when clicked,
scrolled, or focused.

## Live state

Workspace and monitor events cause HyprGlassShell to refresh authoritative
structured monitor state. Each bar uses only the workspace mapped to its own
monitor. If current state cannot be confirmed, the item displays
`Workspace unavailable` and the bar remains running.

All bars consume one application-owned clock. It updates on minute boundaries
and recalculates from local system time on every update.

## Floating and attached geometry

Each monitor owns its bar geometry independently.

By default, the normal bar floats with 12 logical pixels of space at each side
and 8 logical pixels above and below its 44-pixel content. All four corners
have an 18-pixel radius, and the surface reserves 60 logical pixels at the top
of the workspace. Each floating margin and the uniform roundness can be changed
in [Configuration](../configuration/index.md#floating-geometry).

When the monitor's active workspace contains a visible window in Hyprland's
compositor-granted maximized state, that monitor's bar attaches to the display
edge:

- all four shell-owned margins become zero
- all four corners become square, producing one straight full-width strip
- the exclusive area becomes exactly the 44-pixel bar height

Restoring the window or changing to an active workspace without a maximized
window returns that monitor's bar to floating geometry. A maximized window on
an inactive workspace does not attach the visible bar. Hyprland's ordinary
fullscreen mode does not use attached bar geometry.

When desktop animations are enabled, the bar smoothly expands or contracts and
changes its corner radius between the floating and attached forms. Reversing
the state during the transition continues from the current visible position.
When GTK animations are disabled, the bar changes state immediately.

This behavior does not alter Hyprland's `gaps_out` setting. Any compositor
outer gap around application windows remains controlled by Hyprland.

## Material presentation

Each bar starts with the readable neutral GTK material. When Fluid Glass is
enabled, the bar changes to glass only after the compositor confirms that the
exact current target was drawn. Plugin loss or an unconfirmed replacement
restores the neutral material.

Floating glass uses a rounded rectangle. Attached glass uses the same
all-square, full-width rectangle as the GTK bar.

Fluid Glass is enabled for `dash1` by default when the global integration is
enabled. The panel can be kept on its complete neutral material by setting
`fluidGlassEnabled` to `false`; this applies on reload without moving or
recreating the panel.

The primary panel has the stable ID `dash1`. Its display name defaults to
`Dash Panel`, and each monitor instance uses:

```text
hgs:dash:dash1:<output-id>
```

The panel can target all monitors or an explicit set of connector names.
Selected connectors are matched exactly and remain configured while
disconnected. An unresolved selection does not move the panel to another
monitor, so `dash1` may temporarily have no visible instance. See
[Configuration](../configuration/index.md#monitor-targeting) for the current
JSON form.

See [Fluid Glass](../appearance/fluid-glass.md) for configuration and fallback
behavior.

## Current fixed behavior

The current implementation provides one primary top Dash Panel definition.
Bar edge, attached dimensions, layout, and workspace interaction are not
user-configurable. The right region contains no system-status items.
