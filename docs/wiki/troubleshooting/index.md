# Troubleshooting

[Back to the HyprGlassShell Wiki](../index.md)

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

The harness uses temporary XDG directories and a private D-Bus session. It does
not load or unload Hyprland plugins.

## The wrong `hgs` runs

An older installation can shadow this repository because both use the `hgs`
command and `hgs.service` unit names. Use the explicit repository build:

```sh
./build/hgs status
```

Run the read-only diagnostic:

```sh
npm run preflight:legacy
```

The report checks PATH resolution, standard executable locations, user and
system unit locations, and readable user-service state. It does not modify the
legacy installation.

## Hyprland state is unavailable

The status response reports `hyprland.available` as `false` when `hyprctl`
cannot provide a valid active-workspace response. The neutral GTK foundation
surface continues to render.

## Fluid Glass remains neutral

This is expected in the current build. Fluid Glass configuration and protocol
handling exist, but the application starts them with production protocol
activation disabled. Foundation surfaces therefore retain the neutral GTK
material and report no drawn targets.

## Collect non-secret runtime state

With the repository build running:

```sh
./build/hgs status
```

The JSON response contains the current configuration validity, Hyprland
availability, Fluid Glass phase, and surface counts without exposing Fluid
Glass session credentials.
