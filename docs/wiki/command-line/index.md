# Command line

[Back to the HyprGlassShell Wiki](../index.md)

Build and start HyprGlassShell before sending commands:

```sh
npm run bundle
./build/hgs
```

An installed shell answers the same commands as `hgs`, without the `./build/`
prefix. Use `./build/hgs` when a legacy installation still owns the plain
command; see [Getting started](../getting-started/index.md).

## `ping`

```sh
./build/hgs ping
```

Checks whether the running application can answer local requests. A successful
response has exit status 0:

```json
{"ok":true,"result":{"reply":"pong"}}
```

## `status`

```sh
./build/hgs status
```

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
- Fluid Glass phase, generation, and desired/resolved/drawn/neutral target
  counts
- whether any desired surface still requires its neutral fallback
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
- current glass and neutral bar counts
- running state

The response does not expose Fluid Glass session credentials or private
protocol responses.

## `reload`

```sh
./build/hgs reload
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

A material change republishes the current target generation, which means the
bar returns to its neutral material until the compositor confirms it drew the
new generation — the same rule every other republish follows.

An unreadable or invalid file reports a diagnostic and leaves the running
material in place rather than falling back to defaults.

## `settings`

```sh
./build/hgs settings
```

Opens HyprGlassShell Settings. A successful request returns exit status 0 and:

```json
{"ok":true,"result":{"opening":"settings"}}
```

Settings is a separate application. It does not require the shell to be
running, and opening it does not start the shell — so a configuration value
that stops the shell booting can still be corrected. Running the command again
focuses the open window instead of opening a second one.

The window has three pages. Overview reports what the shell is doing now — its
configuration path and validity, the surfaces process and its restart count,
each panel's material and attachment, and Fluid Glass renderer state. General
changes Fluid Glass and the diagnostic level. About reports locations.

Overview and About are read-only. General writes `config.json` and then asks the
running shell to reload; see
[Changing configuration from Settings](../configuration/index.md#changing-configuration-from-settings).

Both reading status and requesting a reload go to the running shell. Neither
starts one, so Settings reports that the shell is not running rather than
launching it.

## `quit`

```sh
./build/hgs quit
```

Requests orderly shutdown. A successful request returns exit status 0 and:

```json
{"ok":true,"result":{"quitting":true}}
```

## Exit behavior

The four implemented commands return status 0 when accepted. An unknown
command returns status 2 with an `unknown-command` error envelope.

If no primary HyprGlassShell process is running, invoking the executable starts
the application rather than acting as a remote health query.
