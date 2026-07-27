# Concepts

[Back to the HyprGlassShell Wiki](../index.md)

## Shell process

HyprGlassShell runs as one GTK application with the application ID
`io.github.coastlinesec.hgs`. A second invocation can send a local command to
the running application.

## Foundation surfaces

The application creates one top-layer foundation surface for each monitor
reported by GTK. These surfaces do not reserve workspace space. Each displays
the project name, output name, and current `Foundation` label.

The current foundation surface proves monitor discovery, layer-shell creation,
local styling, and clean teardown. It is not a user-configurable bar.

Each surface uses a namespace with this form:

```text
hgs:foundation:<output-id>
```

## Hyprland state

At startup, HyprGlassShell requests the active workspace from Hyprland. The
shell keeps only its numeric ID, name, and monitor. Failure to obtain this
state does not prevent the neutral foundation surfaces from rendering.

The current build does not continuously follow workspace events.

## Fluid Glass and the neutral material

HyprFluidGlass is the compositor plugin that can render Fluid Glass for shell
surfaces. Fluid Glass is disabled by default. When enabled, HyprGlassShell
requires a compatible v2 plugin, opens a process-owned session, publishes the
current foundation surfaces, and monitors their compositor presentation.

A foundation surface starts with an opaque neutral GTK material. It becomes
transparent only after HyprGlassShell confirms that the compositor drew the
exact current target. Plugin loss, session loss, event disconnection without
authoritative confirmation, or a stale target restores the neutral material.

See [Fluid Glass](../appearance/fluid-glass.md) for the current configuration
and runtime behavior.
