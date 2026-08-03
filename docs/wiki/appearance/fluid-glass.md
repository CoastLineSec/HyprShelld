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

HyprGlassShell declares one glass target for each current bar, selected by
its layer namespace:

```text
hgs:dash:<panel-id>:<output-id>
```

The declaration carries the material and corner shape only. The compositor
reads the panel's position and visible area directly from the surface, every
frame, including while Hyprland animates it — the shell never describes where
the glass should be drawn.

## Safe presentation behavior

Every bar begins with the neutral GTK material. Configuring Fluid Glass or
finding the plugin is not enough to make that bar transparent. HyprGlassShell
waits until the compositor confirms that glass is drawing on that bar's
exact target.

The confirmation is continuous and independent for every panel target. A
configuration reload or panel change that does not alter what the compositor
draws leaves the bar's presentation untouched. The surface returns to the
neutral material when the plugin reports that target is no longer drawing, or
when confirmation itself is lost — plugin or session loss, heartbeat failure,
event disconnection, monitor removal, and shutdown.

Changing a Dash Panel between floating and maximized attachment glides the
panel's content inside its unmoving layer surface, and the glass follows the
committed clickable region frame by frame. Other bars are unaffected by the
change.

After a plugin reload, HyprGlassShell opens a fresh session, republishes its
declarations, and waits for each exact panel target before restoring its glass
presentation.

## Inspect current state

Run:

```sh
./build/hgs status
```

The `fluidGlass` object reports configuration, transport, plugin compatibility,
renderer readiness, event connection, session phase, generation, the desired
target count, the outputs currently confirmed drawing, the synchronization
result, the exact target IDs currently confirmed drawing, and a safe error
code. The `bars` object
reports each output's target identity and current neutral or glass mode.
Session credentials and private protocol responses are not included.

## Current scope

Fluid Glass applies to Dash Panels on any supported edge. Enabling it changes
the material presentation after current drawing is confirmed; it does not
decide whether a panel is floating or attached, change monitor ownership,
alter input behavior, or add visible content.
