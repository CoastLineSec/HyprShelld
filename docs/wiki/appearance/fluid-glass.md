# Fluid Glass

[Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell supports the HyprFluidGlass v2 runtime protocol for its current
bar surfaces. The integration is disabled by default.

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
color. HyprGlassShell publishes one rounded target for each current bar under:

```text
hgs:bar:<output-id>
```

## Safe presentation behavior

Every bar begins with the neutral GTK material. Configuring Fluid Glass or
finding the plugin is not enough to make that bar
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
counts, synchronization result, and a safe error code. The `bars` object
reports each output's target identity and current neutral or glass mode.
Session credentials and private protocol responses are not included.

## Current scope

Fluid Glass currently applies only to the fixed top bars. Enabling it changes
the material presentation after current drawing is confirmed; it does not
change bar geometry, placement, monitor ownership, input behavior, or visible
content.
