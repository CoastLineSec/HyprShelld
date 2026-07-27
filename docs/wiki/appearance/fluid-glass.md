# Fluid Glass

[Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell supports the HyprFluidGlass v2 runtime protocol for its current
foundation surfaces. The integration is disabled by default.

## Enable the integration

Set `fluidGlass.enabled` in
`${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json`:

```json
{
  "version": 1,
  "fluidGlass": {
    "enabled": true,
    "material": {
      "glassLevel": 0.5,
      "tintEnabled": true,
      "tintColor": "#DCEBFF"
    }
  }
}
```

The current material fields control the glass level, tint state, and tint
color. HyprGlassShell publishes one rounded foundation target for each current
surface under:

```text
hgs:foundation:<output-id>
```

## Safe presentation behavior

Every foundation surface begins with the neutral GTK material. Configuring
Fluid Glass or finding the plugin is not enough to make that surface
transparent. HyprGlassShell waits until the compositor reports that the exact
current target was drawn.

The surface returns to the neutral material when current drawing can no longer
be confirmed, including plugin or session loss, heartbeat failure, event
disconnection, target replacement, monitor removal, and shutdown.

After a plugin reload, HyprGlassShell opens a fresh session, republishes the
current target generation, and waits for a new draw confirmation before
restoring glass presentation.

## Inspect current state

Run:

```sh
./build/hgs status
```

The `fluidGlass` object reports configuration, transport, plugin compatibility,
renderer readiness, event connection, session phase, generation, target
counts, synchronization result, and a safe error code. The `presentation`
object reports current glass and neutral surface counts. Session credentials
and private protocol responses are not included.

## Current scope

Fluid Glass currently applies only to the foundation layer surfaces. The
surface remains the same fixed diagnostic foundation surface; enabling glass
does not make it a configurable bar or change its geometry, layer, monitor
ownership, input behavior, or visible content.
