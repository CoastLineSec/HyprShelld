# Command line

[Back to the HyprShelld Wiki](../index.md)

Build and start HyprShelld before sending commands:

```sh
npm run bundle
./build/hyprshelld
```

An installed shell answers the same commands as `hyprshelld`, without the
`./build/` prefix. The old `hgs` command is not an alias for HyprShelld; see
[Getting started](../getting-started/index.md) before running both products.

Commands talk to the running daemon through its versioned session D-Bus
interface. They do not activate a stopped service.

HyprShelld Settings has its own standalone command and does not require the
HyprShelld service:

```sh
hyprshelld-settings
```

## `ping`

```sh
./build/hyprshelld ping
```

Checks whether the running application can answer local requests. A successful
response has exit status 0:

```json
{"ok":true,"result":{"reply":"pong"}}
```

## `status`

```sh
./build/hyprshelld status
```

With no shell running, every valid daemon command answers

```json
{"ok":false,"error":{"code":"shell-not-running","message":"No HyprShelld instance is running"}}
```

with exit status 3 — a command never starts a shell. `settings` instead opens
HyprShelld Settings directly, which works without a running shell.

Returns exit status 0 and JSON containing:

- application ID
- configuration path and validity
- whether Hyprland state is available
- active workspace ID, name, and monitor when available
- authoritative workspace and floating-or-attached state for each monitor
- whether Fluid Glass is configured
- whether Fluid Glass transport, plugin compatibility, and renderer readiness
  are active
- event connection and synchronization state
- Fluid Glass phase, generation, desired target count, exact target IDs
  currently confirmed drawing, and output-level compatibility state
- the last safe Fluid Glass error code, when present
- the selected compositor-instance identity
- current bar count
- configured Dash Panel ID, display name, enabled state, edge, orientation,
  target mode, configured/resolved/unresolved connectors, and current runtime
  instance IDs
- shared clock availability and formatted text
- per-output panel ID, display name, panel/output runtime instance, monitor,
  namespace, target ID, presentation mode, workspace state, and attachment
  reason
- per-output anchors, margins, thickness, reserved and envelope extents,
  monitor and surface rectangles, corner radii, and Fluid Glass shape
- per-output visibility: state (`visible`, `hidden-grace` or `hidden`),
  whether the surface is mapped, its input state, exclusive zone, and
  whether a hidden surface is still retained
- supervised component ID, kind, lifecycle state, restart count, last exit and
  failure, protocol version, and desired/applied configuration generations
- current glass, neutral and hidden bar counts
- running state

The response does not expose Fluid Glass session credentials or private
protocol responses.

Component state is independent from daemon health. For example, `ping` can
remain healthy while the Dash presentation component is restarting or failed.

## `component restart`

```sh
./build/hyprshelld component restart dash
```

Restarts one known component without restarting the HyprShelld daemon. This
also clears that component's automatic-restart limit. An unknown component or
malformed command returns exit status 2.

## `reload`

```sh
./build/hyprshelld reload
```

Re-reads `config.json` and applies it to the running shell. A successful
request returns exit status 0 and:

```json
{"ok":true,"result":{"reloading":true}}
```

Reload applies the diagnostic level, Fluid Glass material, and primary Dash
Panel definition. Changing the display name preserves every panel/output
runtime identity. Disabling the panel retires its monitor instances; enabling
it creates instances on its current monitor target. Changing monitor targets
retains unaffected instances, retires excluded instances, and creates newly
eligible instances. Reload does not reopen the compositor session, so changing
`fluidGlass.enabled` still requires a restart.

A material change republishes the current target generation. The bar's
presentation follows the per-monitor drawing report throughout, so a
republish that keeps glass drawing never drops the bar to neutral.

An unreadable or invalid file reports a diagnostic and leaves the running
material in place rather than falling back to defaults.

## `settings`

```sh
./build/hyprshelld settings
```

Opens HyprShelld Settings. A successful request returns exit status 0 and:

```json
{"ok":true,"result":{"opening":"settings"}}
```

Settings is a separate application. It does not require the shell to be
running, and opening it does not start the shell — so a configuration value
that stops the shell booting can still be corrected. Running the command again
focuses the open window instead of opening a second one.

The installed `hyprshelld-settings` command opens the same application directly.

See [Settings](../settings/index.md) for how the window is organised and what
each page currently contains.

## `quit`

```sh
./build/hyprshelld quit
```

Requests orderly shutdown. A successful request returns exit status 0 and:

```json
{"ok":true,"result":{"quitting":true}}
```

## Exit behavior

The implemented commands return status 0 when accepted. An unknown
command returns status 2 with an `unknown-command` error envelope.

A bare `hyprshelld` starts the service. A command never does.
