# Command line

[Back to the HyprGlassShell Wiki](../index.md)

Build and start HyprGlassShell before sending commands:

```sh
npm run bundle
./build/hgs
```

Use the repository-local executable while the verified legacy installation
collision remains.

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
- whether Fluid Glass is configured
- Fluid Glass phase and desired/drawn target counts
- whether any desired surface still requires its neutral fallback
- current foundation-surface count
- running state

The response does not expose Fluid Glass session credentials.

## `quit`

```sh
./build/hgs quit
```

Requests orderly shutdown. A successful request returns exit status 0 and:

```json
{"ok":true,"result":{"quitting":true}}
```

## Exit behavior

The three implemented commands return status 0 when accepted. An unknown
command returns status 2 with an `unknown-command` error envelope.

If no primary HyprGlassShell process is running, invoking the executable starts
the application rather than acting as a remote health query.
