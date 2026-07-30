# Configuration

[Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell reads configuration from:

```text
${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json
```

The current schema version is 2. This complete document matches the built-in
defaults:

```json
{
  "version": 2,
  "diagnostics": {
    "level": "info"
  },
  "fluidGlass": {
    "enabled": false,
    "material": {
      "glassLevel": 0.5,
      "blurLevel": null,
      "tintLevel": null,
      "lightMode": false,
      "tintColor": null,
      "refraction": 45,
      "rimBand": 30,
      "bevel": 30,
      "rimWidth": 3,
      "highlight": 0.18,
      "shadow": 0.07,
      "lightAngle": 90,
      "specular": 0.21,
      "chroma": 0.15,
      "edgeDepth": 0.1,
      "lens": 0.12,
      "lensBand": 40,
      "gloss": 0.14
    }
  },
  "dashPanels": {
    "nextOrdinal": 2,
    "panels": [
      {
        "id": "dash1",
        "displayName": "Dash Panel",
        "enabled": true,
        "edge": "top",
        "fluidGlassEnabled": true,
        "monitorTarget": {
          "mode": "all"
        },
        "floatingGeometry": {
          "margins": {
            "top": 8,
            "right": 12,
            "bottom": 8,
            "left": 12
          },
          "roundness": 18
        }
      }
    ]
  }
}
```

## Fields

| Field | Valid values | Default | Current effect |
| --- | --- | --- | --- |
| `version` | Integer `2` | Required | Selects the configuration schema. |
| `diagnostics.level` | `debug`, `info`, `warning`, or `error` | `info` | Sets the minimum diagnostic level after configuration loads. |
| `fluidGlass.enabled` | Boolean | `false` | Enables the HyprFluidGlass v2 session and target lifecycle. The neutral material remains active unless current drawing is confirmed. |
| `dashPanels.nextOrdinal` | Safe integer of at least `2` | `2` | Reserves the next stable Dash Panel ordinal. Creation is not currently exposed. |
| `dashPanels.panels` | Exactly one `dash1` record | Built-in primary panel | Defines the mandatory primary Dash Panel. |
| `dashPanels.panels[0].id` | `dash1` | `dash1` | Stable identity of the primary panel. |
| `dashPanels.panels[0].displayName` | Non-empty string, up to 128 characters | `Dash Panel` | Names the panel in status and future shell controls without changing runtime identity. |
| `dashPanels.panels[0].enabled` | Boolean | `true` | Allows the panel to create instances on its targeted monitors. |
| `dashPanels.panels[0].edge` | `top`, `bottom`, `left`, or `right` | `top` | Places every current instance of the panel on that monitor edge. |
| `dashPanels.panels[0].fluidGlassEnabled` | Boolean | `true` | Allows this panel to use Fluid Glass when the global integration is enabled and available. `false` keeps the panel neutral. |
| `dashPanels.panels[0].monitorTarget.mode` | `all` or `selected` | `all` | Selects every connected monitor or an explicit connector set. |
| `dashPanels.panels[0].monitorTarget.connectors` | Non-empty list of connector names in `selected` mode | Not stored in `all` mode | Selects exact monitor connectors such as `DP-2`. |
| `dashPanels.panels[0].floatingGeometry.margins` | Four non-negative integer side values | `8, 12, 8, 12` | Sets top, right, bottom, and left floating margins in logical pixels. |
| `dashPanels.panels[0].floatingGeometry.roundness` | Integer from `0` through `22` | `18` | Sets the uniform floating corner radius in logical pixels. |

### Monitor targeting

The default `all` target creates one `dash1` instance on every monitor reported
by GTK. To select exact connectors instead:

```json
{
  "version": 2,
  "dashPanels": {
    "nextOrdinal": 2,
    "panels": [
      {
        "id": "dash1",
        "displayName": "Dash Panel",
        "enabled": true,
        "monitorTarget": {
          "mode": "selected",
          "connectors": ["DP-2", "HDMI-A-2"]
        }
      }
    ]
  }
}
```

Connector names are matched exactly. A disconnected selected connector remains
configured and appears as unresolved in `./build/hgs status`. The panel does
not move to an unselected monitor; when no selected connector is connected,
the configured panel temporarily has no visible instance. Reconnecting the
same connector restores its instance.

### Floating geometry

Floating margins are stored independently for each side. This minimal example
places the panel on the right edge with asymmetric margins and 12-pixel
roundness:

```json
{
  "version": 2,
  "dashPanels": {
    "panels": [
      {
        "id": "dash1",
        "edge": "right",
        "floatingGeometry": {
          "margins": {
            "top": 10,
            "right": 25,
            "bottom": 6,
            "left": 18
          },
          "roundness": 12
        }
      }
    ]
  }
}
```

Margins always name physical monitor sides and do not rotate with the panel.
For example, a right-edge panel uses `right` as its outer margin, `left` as its
inward margin, and `top`/`bottom` to shorten its vertical span.

`./build/hgs reload` applies changed floating geometry without restarting the
shell. A floating panel transitions to the new form. An attached panel remains
full-span and square, then uses the new floating form when restored.

Margins that leave no drawable area on a particular monitor make that monitor
instance unavailable; other monitor instances remain unaffected. The
`resolvedFloatingGeometry` field in `./build/hgs status` reports this state.

### Panel material

Fluid Glass is enabled for `dash1` by default. To keep this panel on the neutral
material even when the global integration is enabled:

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

`./build/hgs reload` applies this setting without recreating the panel. Enabling
it keeps the neutral material visible until current glass drawing is confirmed.

### Material

Every numeric field is range-checked against the renderer's own limits, which
reject a whole material rather than clamping a single value.

| Field | Valid values | Default | Current effect |
| --- | --- | --- | --- |
| `glassLevel` | `0`–`1` | `0.5` | Combined frost and tint amount. Drives `blurLevel` and `tintLevel` when those are null. |
| `blurLevel` | `0`–`1`, or null | `null` | Frost only. Null derives it from `glassLevel`. |
| `tintLevel` | `0`–`1`, or null | `null` | Veil strength only. Null derives it from `glassLevel`. |
| `lightMode` | Boolean | `false` | Selects the light or dark veil calibration. |
| `tintColor` | Six-digit hexadecimal color, or null | `null` | Veil color. Null selects the calibrated neutral for the current mode. A color is luminance-normalized against that neutral, so tinting changes hue without changing how bright the glass reads. |
| `refraction` | `0`–`200` | `45` | Edge lensing reach, in design pixels. |
| `rimBand` | `0`–`200` | `30` | Rim band width, in design pixels. |
| `bevel` | `0`–`200` | `30` | Bevel band width, in design pixels. |
| `rimWidth` | `0`–`50` | `3` | Specular rim width, in design pixels. |
| `highlight` | `0`–`2` | `0.18` | Interior highlight along the top and bottom edges. |
| `shadow` | `0`–`2` | `0.07` | Interior shadow along the left and right edges. |
| `lightAngle` | `0`–`360` | `90` | Light direction in degrees; `90` is from the top. |
| `specular` | `0`–`2` | `0.21` | Specular rim strength. |
| `chroma` | `0`–`1` | `0.15` | Chromatic aberration at the refracting edges. |
| `edgeDepth` | `0`–`2` | `0.1` | Inner glass-wall shadow. |
| `lens` | `0`–`1` | `0.12` | Convex magnification strength. |
| `lensBand` | `0`–`200` | `40` | Lens reach, in design pixels. |
| `gloss` | `0`–`2` | `0.14` | Broad surface sheen. Ramps out as the veil thickens. |

Pixel values are design pixels; the compositor applies the output scale once.

## Loading behavior

- A missing file uses all built-in defaults.
- An empty file, invalid JSON, unreadable file, or non-object root uses all
  built-in defaults and reports an invalid configuration.
- Missing fields in a version 2 document use their individual defaults.
- A missing `monitorTarget` in a version 2 panel defaults to `all`.
- A missing `fluidGlassEnabled` in a version 2 panel defaults to `true`.
- A missing `edge` in a version 2 panel defaults to `top`.
- Missing floating geometry fields use the current `8, 12, 8, 12` margins and
  18-pixel roundness.
- Invalid known fields recover independently to their individual defaults.
- An invalid selected monitor target rejects a reload so it cannot replace the
  running valid target policy.
- An invalid floating margin or roundness rejects a reload so it cannot replace
  the running geometry.
- An invalid edge rejects a reload. Changing to a valid edge recreates the
  panel at that edge without changing its runtime identity.
- Unknown fields are ignored and reported as warnings.
- A version 1 document is migrated in memory to version 2. Diagnostics and the
  complete Fluid Glass configuration are preserved, and the mandatory
  all-monitor `dash1` definition is added.
- A version greater than 2 is reported as unsupported and uses defaults.
- A version less than 1 cannot be migrated and uses defaults.

Configuration loading is read-only. In-memory migration does not create,
rewrite, or back up `config.json`.

Enabling Fluid Glass requires a compatible, renderer-ready HyprFluidGlass
plugin in the same Hyprland instance. Missing or incompatible plugin support
does not prevent the shell from running; bars remain neutral.

Use the local status command to see the selected path and current validity:

```sh
./build/hgs status
```
