# Configuration

[Back to the HyprShelld Wiki](../index.md)

HyprShelld reads configuration from:

```text
${XDG_CONFIG_HOME:-$HOME/.config}/hyprshelld/config.json
```

The current schema version is 2. This complete document matches the built-in
defaults:

```json
{
  "version": 2,
  "diagnostics": {
    "level": "info"
  },
  "colors": {
    "source": {
      "kind": "builtin",
      "id": "coastline"
    }
  },
  "theme": {
    "enabled": true,
    "variant": "dark",
    "shell": {
      "colors": true,
      "fluidGlass": true
    },
    "applications": {
      "ghostty": {
        "mode": "default"
      }
    }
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
        "anchoring": true,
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
  },
  "animations": {
    "enabled": true,
    "durationMs": 400
  }
}
```

## Fields

| Field | Valid values | Default | Current effect |
| --- | --- | --- | --- |
| `version` | Integer `2` | Required | Selects the configuration schema. |
| `diagnostics.level` | `debug`, `info`, `warning`, or `error` | `info` | Sets the minimum diagnostic level after configuration loads. |
| `colors.source.id` | `coastline`, `nord`, or `dracula` | `coastline` | Selects the complete dark and light palette available to the theme. |
| `theme.enabled` | Boolean | `true` | Applies HyprShelld visual styling. `false` restores native styling for the shell and managed applications. |
| `theme.variant` | `dark` or `light` | `dark` | Selects the active palette variant and matching Fluid Glass calibration. |
| `theme.shell.colors` | Boolean | `true` | Applies the selected palette to shell surfaces. `false` keeps native GTK colors. |
| `theme.shell.fluidGlass` | Boolean | `true` | Allows shell surfaces to use Fluid Glass when the global integration and per-panel setting are also enabled. |
| `theme.applications.ghostty.mode` | `default` or `colors` | `default` | Keeps Ghostty's own appearance or applies the active HyprShelld terminal palette. |
| `fluidGlass.enabled` | Boolean | `false` | Enables the HyprFluidGlass v2 session and target lifecycle. The neutral material remains active unless current drawing is confirmed. |
| `dashPanels.nextOrdinal` | Safe integer of at least `2` | `2` | Reserves the next stable Dash Panel ordinal. Creation is not currently exposed. |
| `dashPanels.panels` | One through eight panel records; `dash1` is mandatory | Built-in primary panel | Defines the Dash Panel collection. A malformed record costs only itself. |
| `dashPanels.panels[0].id` | `dash1` | `dash1` | Stable identity of the primary panel. |
| `dashPanels.panels[0].displayName` | Non-empty string, up to 128 characters | `Dash Panel` | Names the panel in status and future shell controls without changing runtime identity. |
| `dashPanels.panels[0].enabled` | Boolean | `true` | Allows the panel to create instances on its targeted monitors. |
| `dashPanels.panels[0].anchoring` | Boolean | `true` | Lets a maximized workspace pull the panel to its edge. `false` keeps the panel floating; fullscreen still hides it. |
| `dashPanels.panels[0].edge` | `top`, `bottom`, `left`, or `right` | `top` | Places every current instance of the panel on that monitor edge. |
| `dashPanels.panels[0].fluidGlassEnabled` | Boolean | `true` | Allows this panel to use Fluid Glass when the global integration is enabled and available. `false` keeps the panel neutral. |
| `dashPanels.panels[0].monitorTarget.mode` | `all` or `selected` | `all` | Selects every connected monitor or an explicit connector set. |
| `dashPanels.panels[0].monitorTarget.connectors` | Non-empty list of connector names in `selected` mode | Not stored in `all` mode | Selects exact monitor connectors such as `DP-2`. |
| `dashPanels.panels[0].floatingGeometry.margins` | Four non-negative integer side values | `8, 12, 8, 12` | Sets top, right, bottom, and left floating margins in logical pixels. |
| `dashPanels.panels[0].floatingGeometry.roundness` | Integer from `0` through `22` | `18` | Sets the uniform floating corner radius in logical pixels. |
| `animations.enabled` | Boolean | `true` | Animates Dash Panel motion: attach and detach, hide and reveal, and future widget motion. `false` drops panels straight into place. |
| `animations.durationMs` | Number from `100` through `1000` | `400` | How long panel motion takes, in milliseconds. One knob for every panel animation, shell-side and compositor-side. |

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
configured and appears as unresolved in `./build/hyprshelld status`. The panel does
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

`./build/hyprshelld reload` applies changed floating geometry without restarting the
shell. A floating panel transitions to the new form. An attached panel remains
full-span and square, then uses the new floating form when restored.

Margins that leave no drawable area on a particular monitor make that monitor
instance unavailable; other monitor instances remain unaffected. The
`resolvedFloatingGeometry` field in `./build/hyprshelld status` reports this state.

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

`./build/hyprshelld reload` applies this setting without recreating the panel. Enabling
it keeps the neutral material visible until current glass drawing is confirmed.

### Application colors

Ghostty keeps its existing appearance by default. To apply the selected
HyprShelld Colors palette without changing Ghostty's fonts or layout:

```json
{
  "version": 2,
  "theme": {
    "applications": {
      "ghostty": {
        "mode": "colors"
      }
    }
  }
}
```

`./build/hyprshelld reload` applies the change. Returning the mode to `default`
removes only HyprShelld's managed theme and restores the user's Ghostty
configuration.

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

- If the canonical file is absent but the former
  `${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json` exists,
  HyprShelld reads that file in place. The canonical path takes precedence and
  the former file is never rewritten or deleted automatically.
- A missing file uses all built-in defaults.
- An empty file, invalid JSON, unreadable file, or non-object root uses all
  built-in defaults and reports an invalid configuration.
- Missing fields in a version 2 document use their individual defaults.
- A missing Colors source defaults to the built-in Coastline palette.
- Missing Theme fields preserve the current dark themed appearance. Older
  files that set `fluidGlass.material.lightMode` keep the matching variant.
- An invalid Theme value rejects reload so it cannot replace the running
  presentation.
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
- An invalid Colors source rejects a reload so it cannot replace the current
  complete palette.
- Unknown fields are ignored and reported as warnings.
- A version 1 document is migrated in memory to version 2. Diagnostics and the
  complete Fluid Glass configuration are preserved, and the mandatory
  all-monitor `dash1` definition is added.
- A version greater than 2 is reported as unsupported and uses defaults.
- A version less than 1 cannot be migrated and uses defaults.

Configuration loading is read-only. In-memory migration does not create,
rewrite, or back up `config.json`. The shell never writes the file; only
Settings does.

## Changing configuration from Settings

[HyprShelld Settings](../settings/index.md) writes `config.json` and asks
the running shell to reload. It currently covers the built-in palette on the
Colors page, `fluidGlass.enabled` on the Fluid Glass page,
the Theme controls on the Themes page, `diagnostics.level` under Advanced › Diagnostics, and every
`dashPanels.panels[0]` field on the Dash Panel page, whose Motion group also
edits the shell-wide `animations` section — the animate toggle and the speed
slider. Everything else is edited by hand.

A write changes only the field in question:

- Fields the file does not state stay unstated. Saving a setting does not
  expand a short file into the complete document above.
- Fields HyprShelld does not recognise are preserved exactly, including the
  unknown fields it reports as warnings.
- Key order is preserved. Indentation is normalised to two spaces.
- The file is replaced by writing a sibling temporary file and renaming it over
  the destination, so a reader sees either the previous content or the new
  content, never a partial file. The file keeps its permissions. This is not a
  durability guarantee: a power loss can still lose a completed write.

A write is refused, leaving the file untouched, when:

- the resulting document would be invalid or of an unsupported version, which
  is the same judgement the shell applies when it loads the file;
- the file changed on disk after Settings read it, such as an edit in a text
  editor while the window was open;
- the file is not valid JSON, or its root is not an object. A file in that
  state is left for a person to repair rather than overwritten.

Settings reports a refused write and shows the value currently in the file.

A version 1 document keeps its version when a field version 1 understands is
written, and is raised to version 2 when a field only version 2 has is written.
Writing a Dash Panel field into a version 1 document without raising the version
would leave the value inert, because migration replaces `dashPanels` wholesale.

After a successful write, Settings asks the running shell to reload. The shell
answers the request before it re-reads the file, so a successful request means
the command was accepted rather than that the new values are already live. The
Overview page reports the validity the shell ended up with. When no shell is
running the file is still written, and Settings says nothing changed on screen.

Enabling Fluid Glass requires a compatible, renderer-ready HyprFluidGlass
plugin in the same Hyprland instance. Missing or incompatible plugin support
does not prevent the shell from running; bars remain neutral.

Use the local status command to see the selected path and current validity:

```sh
./build/hyprshelld status
```
