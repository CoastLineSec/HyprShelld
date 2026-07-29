# Concepts

[Back to the HyprGlassShell Wiki](../index.md)

## Shell process

HyprGlassShell runs as one GTK application with the application ID
`io.github.coastlinesec.hgs`. A second invocation can send a local command to
the running application.

## Dash Panel surfaces

The mandatory primary Dash Panel has the stable ID `dash1` and the default
display name `Dash Panel`. It creates one exclusive top-layer runtime instance
for each monitor reported by GTK. Each instance reserves its edge area, shows
the active workspace assigned to its monitor, and shares the application-owned
local clock.

Each runtime instance is owned by its panel ID and output ID and uses a
namespace with this form:

```text
hgs:dash:<panel-id>:<output-id>
```

## Hyprland state

HyprGlassShell requests authoritative structured monitor state from Hyprland.
Workspace, workspace-name, focused-monitor, and monitor events trigger
coalesced refreshes. Each bar displays only the workspace assigned to its own
monitor. A disconnected event socket or an unavailable authoritative response
produces `Workspace unavailable` instead of presenting stale state as current.

## Fluid Glass and the neutral material

HyprFluidGlass is the compositor plugin that can render Fluid Glass for shell
surfaces. Fluid Glass is disabled by default. When enabled, HyprGlassShell
requires a compatible v2 plugin, opens a process-owned session, publishes the
current bars, and monitors their compositor presentation.

A bar starts with an opaque neutral GTK material. It becomes
transparent only after HyprGlassShell confirms that the compositor drew the
exact current target. Plugin loss, session loss, event disconnection without
authoritative confirmation, or a stale target restores the neutral material.

See [Fluid Glass](../appearance/fluid-glass.md) for the current configuration
and runtime behavior.
