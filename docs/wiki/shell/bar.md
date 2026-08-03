# Dash Panel

[Back to Shell](index.md) · [Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell creates runtime instances of its primary Dash Panel on the
monitors selected by its configuration. All monitors are selected by default.
The panel defaults to the top edge and can instead be placed at the bottom,
left, or right edge.

## Layout

The Dash Panel has three stable regions. Horizontal panels present them as
Left, Center, and Right; vertical panels present them as Top, Center, and
Bottom.

- The start region shows the active workspace assigned to the panel's monitor.
  It displays the workspace ID and adds the workspace name when the name is
  useful and differs from the numeric ID.
- The center region shows local date and time using the current locale. Its
  structure is abbreviated weekday, month and day, a centered dot, then hour
  and minute. Seconds are not displayed.
- The end region is structurally present but empty. It does not show
  placeholder system information.

The clock is centered relative to the panel's full span. Long workspace text is
ellipsized and side content shrinks before the center so it cannot displace
the clock from true center.
Vertical panels keep text upright and use compact rows within the panel
thickness.

The workspace item is read-only. It does not switch workspaces when clicked,
scrolled, or focused.

## Live state

Workspace and monitor events cause HyprGlassShell to refresh authoritative
structured monitor state. Each panel uses only the workspace mapped to its own
monitor. If current state cannot be confirmed, the item displays
`Workspace unavailable` and the panel remains running.

All panels consume one application-owned clock. It updates on minute boundaries
and recalculates from local system time on every update.

## Floating and attached geometry

Each monitor owns its panel geometry independently.

By default, the normal panel floats with 12 logical pixels of space at each side
and 8 logical pixels above and below its 44-pixel content. All four corners
have an 18-pixel radius. The floating surface reserves 60 logical pixels on
top or bottom edges and 68 on left or right edges. Each floating margin and the
uniform roundness can be changed
in [Configuration](../configuration/index.md#floating-geometry).

When the monitor's active workspace contains a visible window in Hyprland's
compositor-granted maximized state, that monitor's panel attaches to its
configured display edge:

- all four shell-owned margins become zero
- all four corners become square, producing one straight full-span strip
- the exclusive area becomes exactly the 44-pixel panel thickness

Restoring the window or changing to an active workspace without a maximized
window returns that monitor's panel to floating geometry. A maximized window on
an inactive workspace does not attach the visible panel. Hyprland's ordinary
fullscreen mode does not use attached panel geometry.

Attachment itself is a per-panel choice. With `anchoring` disabled in
[Configuration](../configuration/index.md), the panel keeps its floating
placement no matter what the windows do; `hgs status` then shows the panel
`floating` while the attachment reason still reports
`active-workspace-maximized` — the compositor's reality the panel declined.
Fullscreen still hides an unanchored panel.

The shell itself glides the panel between its floating and attached forms:
the content travels inside a constant layer surface, the clickable region
travels with it, and the compositor derives the glass rectangle from that
same committed state every frame. The `animations` section in
[Configuration](../configuration/index.md) is the one control for this
motion — disabling it drops the panel straight into place, and
`animations.durationMs` sets how long the glide takes. The GTK reduced
motion preference is honored the same as disabling.

This behavior does not alter Hyprland's `gaps_out` setting. Any compositor
outer gap around application windows remains controlled by Hyprland.

## Fullscreen visibility

When a monitor's active workspace enters fullscreen, that monitor's panel
slides off its edge: the shell releases the panel's reserved space and moves
the surface just off the output, and Hyprland animates the move — the glass
rides along on the same surface. The hidden surface is held briefly, so
leaving fullscreen quickly slides the same panel straight back.

This slide obeys the same `animations` configuration as attachment motion:
the shell pushes a Hyprland layer rule scoped to its own `hgs:dash`
namespaces at runtime — enabling a slide, or `no_anim` when animations are
off — and drives the layer animation speed from `animations.durationMs`.
The push repeats whenever Hyprland reloads its configuration, so a reload
cannot silently strip the profile. No Hyprland configuration file is
modified.

A panel that stays hidden releases its surface and retires its glass, which
lets fullscreen content scan out directly. Leaving fullscreen later creates a
fresh panel at its resting position with Hyprland's layer-open animation; it
starts on the neutral material until glass is confirmed again.

## Material presentation

Each panel starts with the readable neutral GTK material. When Fluid Glass is
enabled, the panel changes to glass only while the compositor's per-monitor
liveness report confirms glass is drawing on that panel's monitor. Plugin
loss, session loss, or an observed not-drawing report restores the neutral
material; republishing targets never does.

Floating glass uses a rounded rectangle. Attached glass uses the same
all-square, full-span rectangle as the GTK panel.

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

The current implementation provides one primary Dash Panel definition. Its
edge is configurable, while its 44-pixel thickness, attached dimensions,
layout content, and workspace interaction remain fixed. The end region contains
no system-status items.
