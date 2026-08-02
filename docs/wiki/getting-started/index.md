# Getting started

[Back to the HyprGlassShell Wiki](../index.md)

The current repository supports development, isolated runtime verification, and
a system installation that runs the shell from a systemd user service.

## Requirements

The environment verifier requires:

- AGS major version 3
- Gnim 1.9.1 or newer within major version 1
- GJS 1.79 or newer
- GTK 4 and gtk4-layer-shell
- Node.js 22.6 or newer
- npm

Hyprland is required to launch the shell or run the nested runtime check.
libadwaita is detected but optional.

## Prepare the repository

Install the repository-owned JavaScript tools, then generate the ignored local
declarations and system-package links:

```sh
npm ci
npm run bootstrap
npm run verify:environment
```

`npm run bootstrap` does not install system packages or change the active
desktop session.

## Build and check

Run the complete repository check:

```sh
npm run check
```

This verifies the environment, type-checks first-party source, runs automated
tests, creates `build/hgs` and `build/hgs.js`, validates the systemd user unit,
and tests a staged installation layout.

`build/hgs` is a small launcher; `build/hgs.js` beside it holds the shell itself.
Both are required, and the launcher uses the copy next to it when present.

The nested runtime check is separate:

```sh
npm run verify:runtime
```

It launches the repository build in a temporary nested Hyprland session. Exit
status 77 means the required nested environment was unavailable; it is a skip,
not a pass.

The Fluid Glass runtime check is also separate:

```sh
npm run verify:runtime:glass
```

It builds and tests the current HyprFluidGlass checkout in a temporary
directory, then loads that artifact only into a disposable nested Hyprland
instance. The check verifies drawing, fallback after plugin loss, recovery
after reload, and cleanup. It does not install the plugin or alter the primary
Hyprland instance.

## Launch and stop the development build

From an active Hyprland session:

```sh
npm run bundle
./build/hgs
```

The first command creates the ignored repository-local executable. Leave the
shell process running and stop it cleanly from another terminal:

```sh
./build/hgs quit
```

## Install

```sh
sudo make install
systemctl --user enable --now hgs.service
```

This installs the shell module to `/usr/share/hgs/hgs.js`, its launcher to
`/usr/bin/hgs`, and the user unit to `/usr/lib/systemd/user/hgs.service`. The
service starts the shell with the graphical session and restarts it on failure.
`make uninstall` removes every installed path.

An installed shell answers the same commands as the repository build, without
the `./build/` prefix:

```sh
hgs status
```

## Legacy command collision

An older Go or Quickshell installation can own the same `hgs` executable or
`hgs.service` name. A user unit in `~/.config/systemd/user/` also shadows the
installed one. Diagnose a machine with:

```sh
npm run preflight:legacy
```

The preflight is read-only. Exit status 2 means it confirmed a collision; it
does not remove, stop, enable, disable, or replace anything. While a collision
exists, use `./build/hgs` so the command is unambiguous.
