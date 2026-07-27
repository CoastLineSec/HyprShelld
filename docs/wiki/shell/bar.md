# Bar

[Back to Shell](index.md) · [Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell creates one exclusive top bar for each monitor reported by
GTK. The bar has fixed placement and a fixed current layout.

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

## Material presentation

Each bar starts with the readable neutral GTK material. When Fluid Glass is
enabled, the bar changes to glass only after the compositor confirms that the
exact current target was drawn. Plugin loss or an unconfirmed replacement
restores the neutral material.

Bar namespaces use:

```text
hgs:bar:<output-id>
```

See [Fluid Glass](../appearance/fluid-glass.md) for configuration and fallback
behavior.

## Current fixed behavior

The current implementation provides one top bar per monitor. Bar edge, size,
layout, and workspace interaction are not user-configurable. The right region
contains no system-status items.
