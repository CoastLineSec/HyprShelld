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
surfaces. HyprGlassShell currently contains configuration and protocol handling
for that integration, but production protocol activation is disabled.

A foundation surface therefore keeps its opaque neutral GTK material even when
`fluidGlass.enabled` is `true`. HyprGlassShell does not make a surface
transparent merely because the plugin is installed or configured.
