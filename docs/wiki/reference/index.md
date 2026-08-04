# Reference

[Back to the HyprShelld Wiki](../index.md)

## Locations and identifiers

| Item | Value |
| --- | --- |
| Application ID | `io.github.coastlinesec.hyprshelld` |
| Configuration | `${XDG_CONFIG_HOME:-$HOME/.config}/hyprshelld/config.json` |
| Former configuration fallback | `${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json` when the canonical file is absent |
| Repository launcher | `build/hyprshelld` |
| Repository shell module | `build/hyprshelld.js` |
| User service name | `hyprshelld.service` |
| Primary Dash Panel ID | `dash1` |
| Dash Panel runtime instance | `<panel-id>@<output-id>` |
| Bar window name | `<panel-id>-<output-id>` |
| Layer namespace | `hyprshelld:dash:<panel-id>:<output-id>` |
| Fluid Glass target ID | `dash-<panel-id>-<output-id>` |
| Bar edge and layer | Configured edge (`top`, `bottom`, `left`, or `right`), overlay layer |
| Bar content height | 44 logical pixels |
| Clock format | Locale-formatted abbreviated weekday, month and day, ` · `, then hour and minute |

Output IDs contain ASCII letters, digits, dots, underscores, and hyphens.
Collisions within one process receive a numeric suffix.

## Bar geometry

| State | Margins (top, right, bottom, left) | Corner radii (top-left, top-right, bottom-right, bottom-left) | Reserved height | Fluid Glass shape |
| --- | --- | --- | --- | --- |
| Floating default | `8, 12, 8, 12` | `18, 18, 18, 18` | `60` | Rounded rectangle |
| Attached | `0, 0, 0, 0` | `0, 0, 0, 0` | `44` | Rounded rectangle with zero radius |

All dimensions are logical pixels. The material rectangle begins at the left
and top margins, is 44 pixels high, and spans the monitor width minus both
horizontal margins.

Floating margins are configurable per side and floating roundness accepts
integers from 0 through 22. The attached row is fixed.

The bar contains a leading workspace region, a true-centered clock region, and
an empty trailing region. The workspace item is read-only. The clock uses
local system time and does not display seconds.

## Configuration defaults

| Field | Default |
| --- | --- |
| Schema version | `2` |
| Primary Dash Panel | `dash1`, display name `Dash Panel`, enabled, targets all monitors |
| Floating Dash Panel geometry | Margins `8, 12, 8, 12`; roundness `18` |
| Diagnostic level | `info` |
| Fluid Glass enabled | `false` |
| Glass level | `0.5` |
| Tint color | `null` (calibrated neutral) |

## Local commands

| Command | Successful exit status | Purpose |
| --- | --- | --- |
| `./build/hyprshelld ping` | `0` | Check local request handling. |
| `./build/hyprshelld status` | `0` | Return non-secret runtime state as JSON. |
| `./build/hyprshelld reload` | `0` | Re-read and apply the configuration file. |
| `./build/hyprshelld settings` | `0` | Open the HyprShelld Settings application. |
| `./build/hyprshelld quit` | `0` | Request orderly shutdown. |
| Unknown command | `2` | Return an `unknown-command` error. |

## Development commands

| Command | Purpose |
| --- | --- |
| `npm run bootstrap` | Generate ignored declarations and system-package links. |
| `npm run verify:environment` | Verify the required development environment. |
| `npm run typecheck` | Type-check first-party TypeScript and TSX. |
| `npm test` | Run automated unit and contract tests. |
| `npm run bundle` | Create `build/hyprshelld` and `build/hyprshelld.js`. |
| `npm run verify:systemd` | Validate the user unit against the local bundle. |
| `npm run verify:install` | Exercise a temporary staged installation. |
| `npm run verify:runtime` | Exercise the bundle in nested Hyprland. |
| `npm run verify:runtime:glass` | Build and test HyprFluidGlass, then prove drawing and recovery in nested Hyprland. |
| `npm run check` | Run the normal complete repository check. |
| `npm run preflight:legacy` | Inspect for a legacy installation collision without modifying it. |

The environment verifier accepts AGS major version 3, Gnim 1.9.1 or newer
within major version 1, GJS 1.79 or newer, and Node.js 20 or newer. GTK 4 and
gtk4-layer-shell must be available.
