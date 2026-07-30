# Fluid Glass

[Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell supports the HyprFluidGlass v2 runtime protocol for its current
bar surfaces. The integration is disabled by default.

## Enable the integration

Set `fluidGlass.enabled` in
`${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json`:

```json
{
  "version": 2,
  "fluidGlass": {
    "enabled": true
  }
}
```

Every material field is optional and defaults to the calibrated reference
material, so enabling the integration is enough to get the intended look. See
[Configuration](../configuration/index.md) for the full field list.

The primary Dash Panel also has its own `fluidGlassEnabled` boolean, which
defaults to `true`. Setting it to `false` keeps that panel on the neutral
material even while the global integration remains enabled:

```json
{
  "version": 2,
  "fluidGlass": {
    "enabled": true
  },
  "dashPanels": {
    "panels": [
      {
        "id": "dash1",
        "fluidGlassEnabled": false
      }
    ]
  }
}
```

Reloading applies the panel setting without restarting or moving the panel.
When re-enabled, the neutral material remains visible until current glass
drawing is confirmed.

## The veil

The material's most consequential field is `tintColor`, because the veil is a
luminance compression rather than an overlay: the veil color's brightness
becomes the glass's brightness. `null`, the default, selects a calibrated
neutral derived from `glassLevel` and `lightMode`.

Setting a color does not override that calibration. The color is
luminance-normalized against the neutral first, so its hue rides in while the
material keeps the brightness it was calibrated for:

```json
{
  "version": 2,
  "fluidGlass": {
    "enabled": true,
    "material": { "tintColor": "#7AA2F7" }
  }
}
```

HyprGlassShell publishes one target for each current bar under:

```text
hgs:dash:<panel-id>:<output-id>
```

The target follows the panel's current geometry. A floating panel uses a rounded
rectangle. A panel attached to a maximized workspace uses a full-span
zero-radius rectangle.

## Safe presentation behavior

Every bar begins with the neutral GTK material. Configuring Fluid Glass or
finding the plugin is not enough to make that bar
transparent. HyprGlassShell waits until the compositor reports that the exact
current target was drawn.

The surface returns to the neutral material when current drawing can no longer
be confirmed, including plugin or session loss, heartbeat failure, event
disconnection, target replacement, monitor removal, and shutdown.

When a compatible plugin supports presentation handoff, changing a Dash Panel
between floating and maximized attachment animates the glass with the panel.
Glass remains continuous during the movement, including when the transition is
reversed. Other drawn panels remain glass during the same update. When geometry
morphing is unavailable, the panel safely changes directly between its endpoint
shapes.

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

Fluid Glass applies to Dash Panels on any supported edge. Enabling it changes
the material presentation after current drawing is confirmed; it does not
decide whether a panel is floating or attached, change monitor ownership,
alter input behavior, or add visible content.
