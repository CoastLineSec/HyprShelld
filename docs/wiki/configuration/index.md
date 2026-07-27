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
      "tintEnabled": true,
      "tintColor": "#DCEBFF"
    }
  }
}
```

## Fields

| Field | Valid values | Default | Current effect |
| --- | --- | --- | --- |
| `version` | Integer `1` | Required | Selects the configuration schema. |
| `diagnostics.level` | `debug`, `info`, `warning`, or `error` | `info` | Sets the minimum diagnostic level after configuration loads. |
| `fluidGlass.enabled` | Boolean | `false` | Records whether Fluid Glass is configured. Production rendering activation remains disabled. |
| `fluidGlass.material.glassLevel` | Finite number from `0` through `1` | `0.5` | Supplies the configured Fluid Glass material level. |
| `fluidGlass.material.tintEnabled` | Boolean | `true` | Supplies the configured tint state. |
| `fluidGlass.material.tintColor` | Six-digit hexadecimal color | `#DCEBFF` | Supplies the configured tint color. Accepted lowercase digits are normalized to uppercase in memory. |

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

Use the local status command to see the selected path and current validity:

```sh
./build/hgs status
```
