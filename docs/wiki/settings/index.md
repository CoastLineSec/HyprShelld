# Settings

[Back to the HyprShelld Wiki](../index.md)

HyprShelld Settings is installed with the shell and runs as a separate
application:

```sh
hyprshelld-settings
```

It does not require the HyprShelld service to be running, and opening it does not
start the service. This keeps configuration and diagnostics available when the
shell is stopped or cannot load its configuration. Running the command again
focuses the existing window.

`hyprshelld settings` opens the same application from the HyprShelld command line.

## Navigation

The sidebar groups implemented settings into stable areas. Search finds both
visible names and familiar configuration terms.

The navigation plane uses the HyprShelld glass treatment while settings remain on a
quiet, high-legibility content surface. The window follows the system font,
scaling, colour scheme, accessibility settings, and reduced-motion preference.

## Current pages

| Page | Contents |
| --- | --- |
| Home | HyprShelld service state, connected monitors, and useful destinations |
| Dash Panel | Live preview, visibility, edge, monitor targeting, motion, material, and floating geometry |
| Colors | Built-in dark and light palette selection and previews |
| Themes | Dark or light appearance, shell colors, Fluid Glass surface policy, Ghostty colors, and native fallback |
| Fluid Glass | Whether shell panels use the glass material |
| Advanced › Diagnostics | Current shell state and diagnostic detail |
| About | Application and configuration locations |

Changes are validated before replacing `config.json`. When the HyprShelld service is
running, Settings requests a live reload. When it is not running, the saved
configuration is used the next time HyprShelld starts.

The Colors page provides Coastline, Nord, and Dracula. The Themes page applies
the selected dark or light variant to shell surfaces and can apply its terminal
palette to Ghostty. Turning the HyprShelld theme off restores native styling.
Fluid Glass also requires the global Fluid Glass integration and the surface
switches that apply to each panel.

### Dash Panel

The preview reflects the panel edge, floating margins, corner radius, enabled
state, and material choice while they are edited.

The panel Fluid Glass switch is subordinate to the shell-wide Fluid Glass
setting. Turning it off uses the neutral material for that panel.

Choosing **Selected Monitors** starts with the currently connected monitors.
Configured connectors remain selected while disconnected, and the last selected
connector cannot be removed until the target is changed back to **All
Monitors**.
