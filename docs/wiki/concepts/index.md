# Concepts

[Back to the HyprShelld Wiki](../index.md)

## Service resilience

HyprShelld uses the service identity `io.github.coastlinesec.hyprshelld`. Its
command line and Settings application use a versioned session D-Bus interface
to inspect and manage the running service. Inspection never starts a stopped
service.

If Dash presentation stops responding, the service keeps its command interface
available and attempts recovery. `hyprshelld status` reports whether Dash has
applied the latest configuration, and `hyprshelld component restart dash`
provides focused manual recovery.

## Dash Panel surfaces

The mandatory primary Dash Panel has the stable ID `dash1` and the default
display name `Dash Panel`. Its presentation component creates one exclusive
overlay-layer runtime instance for each monitor reported by GTK. Each instance
reserves its edge area, shows the active workspace assigned to its monitor,
and shares the component-owned local clock.

Each runtime instance is owned by its panel ID and output ID and uses a
namespace with this form:

```text
hyprshelld:dash:<panel-id>:<output-id>
```

## Hyprland state

HyprShelld requests authoritative structured monitor state from Hyprland.
Workspace, workspace-name, focused-monitor, and monitor events trigger
coalesced refreshes. Each bar displays only the workspace assigned to its own
monitor. A disconnected event socket or an unavailable authoritative response
produces `Workspace unavailable` instead of presenting stale state as current.

## Fluid Glass and the neutral material

HyprFluidGlass is the compositor plugin that can render Fluid Glass for shell
surfaces. Fluid Glass is disabled by default. When enabled, HyprShelld
requires a compatible v2 plugin, opens a process-owned session, publishes the
current bars, and monitors their compositor presentation.

A bar starts with an opaque neutral GTK material. It becomes transparent
only while the compositor reports that glass is drawing for that exact bar.
Plugin loss, session loss, event disconnection, or an observed
not-drawing report restores the neutral material.

See [Fluid Glass](../appearance/fluid-glass.md) for the current configuration
and runtime behavior.
