# ADR 0001: Shell service foundation

Status: Accepted

## Context

HyprGlassShell is one long-lived AGS and GTK process responsible for shell
surfaces and their supporting services. Future full applications are separate
GTK application processes. They may share libraries and contracts with the
shell, but they do not run as widgets inside the shell process.

The shell needs stable boundaries for configuration, diagnostics, Hyprland
state, and HyprFluidGlass before product surfaces begin to depend on them.
Widgets and presentation components must consume application-owned adapters or
view models. They must not execute system commands, edit compositor
configuration, or communicate with the compositor plugin directly.

## Decision

### Application ownership

`HgsApplication` owns one instance of each process-wide service:

- `ConfigService`
- `DiagnosticService`
- `HyprlandService`
- `FluidGlassService`
- `SurfaceManager`

`ShellLifecycle` serializes startup and shutdown. Startup occurs in this order:

1. Load and validate HGS configuration.
2. Apply the configured diagnostic level.
3. Probe read-only Hyprland state.
4. Initialize the Fluid Glass service state.
5. Start monitor surface reconciliation and declare desired targets.

Shutdown occurs in this order:

1. Stop accepting surface-target changes.
2. Clear desired targets.
3. Close or abandon the Fluid Glass session safely.
4. Cancel the Hyprland adapter.
5. Destroy shell surfaces.
6. Remove application CSS.
7. Release the application hold and quit.

Shutdown waits for in-progress startup. Partial startup failures retain enough
ownership state for the normal shutdown path to unwind services already
started. A failed cleanup step does not skip later cleanup steps.

### Configuration contract

HGS owns a versioned JSON document at:

```text
${XDG_CONFIG_HOME:-$HOME/.config}/hyprglassshell/config.json
```

Schema version 1 contains only the diagnostic level and the initial Fluid Glass
enable/material values. A missing file uses built-in defaults without creating
a file. Invalid JSON, a wrong root type, an invalid version, or an unreadable
file uses safe defaults and emits structured diagnostics. Invalid fields in a
supported version recover independently. Unknown keys are ignored with a
warning. A newer version is marked unsupported; an older version is rejected as
requiring an unimplemented migration. The effective configuration is deeply
frozen before consumers receive it.

Loading is read-only. A future writer must:

1. Validate the complete candidate document before opening any destination.
2. Create a mode-`0600` temporary file in the configuration file's directory.
3. Write the complete serialized document and flush it.
4. Call `fsync` on the temporary file where supported.
5. Atomically rename the temporary file over `config.json`.
6. Call `fsync` on the containing directory where supported.
7. Preserve a separately validated last-known-good document before replacing a
   valid current file.
8. Leave the current file and backup untouched when validation or writing
   fails, remove abandoned temporary files, and report the failure through the
   diagnostic service.

No configuration writer, settings interface, backup mutation, or automatic
migration is implemented by this decision.

### Diagnostic boundary

Diagnostics use the levels `debug`, `info`, `warning`, and `error`. Records have
stable level, code, message, and structured context fields. The default sink
formats records for stderr or the systemd journal. Tests can inject a capture
sink. Context keys containing token, secret, password, credential, or
authorization are redacted recursively. Services do not log complete user
configuration documents or Fluid Glass ownership tokens.

### Hyprland boundary

Hyprland access is centralized behind an asynchronous command runner and typed
client. The initial adapter executes only:

```text
hyprctl -j activeworkspace
```

It exposes only workspace id, name, and monitor. Missing executables, command
failure, timeout, cancellation, malformed JSON, and unexpected response shapes
produce typed failures and do not stop shell rendering. No dispatcher, event
socket, or Hyprland configuration edit is part of this decision.

### HyprFluidGlass v2 boundary

HGS uses only the generic HyprFluidGlass v2 dispatcher:

```text
hyprctl -j hyprfluidglass '<v2 request JSON>'
```

The command is passed as an argument vector; it is never evaluated by a shell.
The client supports `capabilities`, `status`, `session.open`,
`session.replace`, `session.heartbeat`, `session.close`, and `target.inspect`.
Requests include `version: 2` and a unique `request_id`. Responses must use the
v2 success or error envelope before operation-specific fields are accepted.

One HGS process owns at most one plugin session. Session tokens remain in memory
only and are never included in status or diagnostics. Each session starts at
generation zero. Desired target changes publish complete replacement
generations with monotonically increasing generation numbers. Rapid changes
coalesce behind an in-flight publication. A replacement response can affect
state only when its operation epoch, session, token, and generation remain
current.

The service models disabled, unavailable, incompatible, renderer-not-ready,
opening, active, publishing, target-resolution, draw-acknowledgement, drawn,
degraded, reconnecting, closing, and closed phases. It schedules heartbeats at
half the granted lease, fails closed at lease expiry, retries transport/session
loss with bounded exponential backoff, and opens a fresh session after plugin
reload or ownership loss.

### Fallback invariant

A shell surface remains on its normal GTK material unless its exact target is
positively reported as `drawn` for the active session owner and current
generation. Missing plugins, incompatible capabilities, renderer startup,
unresolved or merely attached targets, stale acknowledgements, heartbeat
failure, lease expiry, plugin reload, target removal, and shutdown all require
the GTK fallback.

Target readiness events are not durable authority after an event-socket
disconnect. On a current stream, HGS accepts a draw acknowledgement only after
validating the owner, generation, and target id, and it can confirm current
state through `target.inspect`. Older responses cannot authorize a newer surface
state.

The application currently starts `FluidGlassService` with protocol activation
disabled. It declares desired foundation targets and reports fallback status,
but it sends no v2 request, opens no plugin session, and never changes GTK
opacity. Visual activation is a later decision and test stage.

### Target identity

Each foundation surface receives one identity derived from its normalized,
process-unique output id:

```text
surface id: <output-id>
namespace:  hgs:foundation:<output-id>
target id:  foundation-<output-id>
```

The same identity object supplies the layer-shell namespace and the future
plugin selector. `SurfaceManager` allocates suffixes when normalized output ids
collide, adds a target when a monitor surface is created, and removes it when
the monitor disappears. Removing or recreating a target clears observed draw
state, so a new surface cannot inherit a stale acknowledgement.

## Consequences

- Product UI remains independent of subprocess and plugin protocols.
- Neutral GTK rendering works when Hyprland state or Fluid Glass is unavailable.
- Configuration, protocol parsing, lifecycle policy, and retry behavior are
  testable without GTK or a compositor.
- The shell has an isolated nested-Hyprland test boundary for real layer-shell
  startup and teardown.
- Live Fluid Glass publication and transparency remain intentionally deferred;
  the presence of the service architecture does not claim visual glass support.
