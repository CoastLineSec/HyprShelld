# Configuration

[Back to the HyprGlassShell Wiki](../index.md)

HyprGlassShell reads configuration from:

```text
${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json
```

The current schema version is 1. This complete document matches the built-in
defaults:

```json
{
  "version": 1,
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
  }
}
```

## Fields

| Field | Valid values | Default | Current effect |
| --- | --- | --- | --- |
| `version` | Integer `1` | Required | Selects the configuration schema. |
| `diagnostics.level` | `debug`, `info`, `warning`, or `error` | `info` | Sets the minimum diagnostic level after configuration loads. |
| `fluidGlass.enabled` | Boolean | `false` | Enables the HyprFluidGlass v2 session and target lifecycle. The neutral material remains active unless current drawing is confirmed. |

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
- Missing fields in a version 1 document use their individual defaults.
- Invalid known fields recover independently to their individual defaults.
- Unknown fields are ignored and reported as warnings.
- A version greater than 1 is reported as unsupported and uses defaults.
- A version less than 1 is rejected because no migration is implemented and
  uses defaults.

Configuration loading is read-only. It does not create, rewrite, migrate, or
back up `config.json`.

Enabling Fluid Glass requires a compatible, renderer-ready HyprFluidGlass
plugin in the same Hyprland instance. Missing or incompatible plugin support
does not prevent the shell from running; bars remain neutral.

Use the local status command to see the selected path and current validity:

```sh
./build/hgs status
```
