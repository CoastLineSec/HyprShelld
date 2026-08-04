# Troubleshooting

[Back to the HyprShelld Wiki](../index.md)

## Bootstrap or environment verification fails

Run:

```sh
npm ci
npm run bootstrap
npm run verify:environment
```

The environment report identifies missing commands, unsupported versions,
missing GTK libraries, unavailable GIR namespaces, stale system-package links,
and missing generated declarations. Re-run the bootstrap after AGS or Gnim is
updated.

## Nested runtime verification is skipped

`npm run verify:runtime` requires `Hyprland`, `hyprctl`,
`dbus-run-session`, `gdbus`, and a parent Wayland session. Exit status 77 is a
skip and does not verify runtime behavior.

The no-plugin harness uses temporary XDG directories and a private D-Bus
session. It does not load or unload Hyprland plugins.

`npm run verify:runtime:glass` additionally requires the adjacent
HyprFluidGlass checkout and its CMake build dependencies. It builds a temporary
artifact and loads it only into the nested compositor. Set
`HYPRSHELLD_PRESERVE_GLASS_ARTIFACTS=1` when a failed run must retain its temporary
logs and build files for diagnosis.

## A legacy shell is still running

HyprShelld uses the `hyprshelld` command and `hyprshelld.service`. An older
HyprGlassShell installation may still run separately as `hgs.service`, which
can create duplicate panels or compete for shell integrations. Inspect the
current repository build directly with:

```sh
./build/hyprshelld status
```

Run the read-only diagnostic:

```sh
npm run preflight:legacy
```

The report checks the former `hgs` command, standard executable locations,
`hgs.service` unit locations, and readable user-service state. It does not
modify the legacy installation.

## A bar reports `Workspace unavailable`

The workspace item uses this restrained state when HyprShelld cannot
confirm authoritative monitor workspace data. The status response reports
`hyprland.available` as `false`, or the matching entry under
`bars.outputs` has `workspace.available` set to `false`.

The bar continues to render. HyprShelld reconnects its Hyprland event
socket and refreshes structured monitor state after relevant events. A
temporary query failure is retried with bounded delays.

## A maximized window does not attach the Dash Panel

Attachment follows the compositor-granted state on each monitor's active
workspace. Inspect `hyprland.attachments` and the matching entry under
`bars.outputs`:

```sh
./build/hyprshelld status
```

An attached output reports `attachment` as `attached`,
`attachmentReason` as `active-workspace-maximized`, zero margins, and a
reserved extent of 44. Its material rectangle spans the configured monitor edge,
all four corner radii are zero, and its Fluid Glass shape is a zero-radius
rounded rectangle. A maximized window on an inactive workspace does not attach
the visible panel. Ordinary fullscreen uses a different Hyprland mode and does
not use attached panel geometry.

Hyprland's own `gaps_out` can still leave compositor-managed space around
application windows. HyprShelld does not change that setting.

## Fluid Glass remains neutral

Fluid Glass is disabled by default. Confirm that the effective configuration
sets `fluidGlass.enabled` to `true`, then inspect:

```sh
./build/hyprshelld status
```

The bar remains neutral while the plugin is missing, incompatible, not
renderer-ready, disconnected, opening a session, publishing a target, or
waiting for current draw confirmation. `fluidGlass.phase`,
`lastSynchronization`, `lastErrorCode`, and the target counts identify the
current safe failure state.

If a compatible plugin reloads, HyprShelld discards the previous session,
keeps the bar neutral, opens a fresh session, republishes the target, and
waits for a new draw confirmation.

## Collect non-secret runtime state

With the repository build running:

```sh
./build/hyprshelld status
```

The JSON response contains the current configuration validity, Hyprland
availability, Fluid Glass compatibility and synchronization state, and
bar state without exposing Fluid Glass session credentials.
