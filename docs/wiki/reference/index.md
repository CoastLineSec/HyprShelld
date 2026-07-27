# Reference

[Back to the HyprGlassShell Wiki](../index.md)

## Locations and identifiers

| Item | Value |
| --- | --- |
| Application ID | `io.github.coastlinesec.hgs` |
| Configuration | `${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json` |
| Repository build | `build/hgs` |
| User service name | `hgs.service` |
| Foundation window name | `foundation-<output-id>` |
| Layer namespace | `hgs:foundation:<output-id>` |
| Fluid Glass target ID | `foundation-<output-id>` |

Output IDs contain ASCII letters, digits, dots, underscores, and hyphens.
Collisions within one process receive a numeric suffix.

## Configuration defaults

| Field | Default |
| --- | --- |
| Schema version | `1` |
| Diagnostic level | `info` |
| Fluid Glass enabled | `false` |
| Glass level | `0.5` |
| Tint enabled | `true` |
| Tint color | `#DCEBFF` |

## Local commands

| Command | Successful exit status | Purpose |
| --- | --- | --- |
| `./build/hgs ping` | `0` | Check local request handling. |
| `./build/hgs status` | `0` | Return non-secret runtime state as JSON. |
| `./build/hgs quit` | `0` | Request orderly shutdown. |
| Unknown command | `2` | Return an `unknown-command` error. |

## Development commands

| Command | Purpose |
| --- | --- |
| `npm run bootstrap` | Generate ignored declarations and system-package links. |
| `npm run verify:environment` | Verify the required development environment. |
| `npm run typecheck` | Type-check first-party TypeScript and TSX. |
| `npm test` | Run automated unit and contract tests. |
| `npm run bundle` | Create `build/hgs`. |
| `npm run verify:systemd` | Validate the user unit against the local bundle. |
| `npm run verify:install` | Exercise a temporary staged installation. |
| `npm run verify:runtime` | Exercise the bundle in nested Hyprland. |
| `npm run verify:runtime:glass` | Build and test HyprFluidGlass, then prove drawing and recovery in nested Hyprland. |
| `npm run check` | Run the normal complete repository check. |
| `npm run preflight:legacy` | Inspect for a legacy installation collision without modifying it. |

The environment verifier accepts AGS major version 3, Gnim 1.9.1 or newer
within major version 1, GJS 1.79 or newer, and Node.js 20 or newer. GTK 4 and
gtk4-layer-shell must be available.
