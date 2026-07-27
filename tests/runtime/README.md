# Nested Hyprland runtime verification

`npm run verify:runtime` launches the local `build/hgs` bundle inside a temporary,
nested Hyprland session. It verifies that the shell becomes reachable, creates at
least one foundation layer surface with the expected namespace, reports the neutral
Fluid Glass fallback state, and tears the surface down after a clean quit request.

The harness creates private runtime, config, state, cache, home, and D-Bus locations
under a temporary directory. It never loads or unloads a Hyprland plugin and never
targets the parent compositor with `hyprctl`. Only process groups created by the
harness are terminated during cleanup.

The harness is intentionally structured so a later plugin-enabled phase can load a
specific HyprFluidGlass build only into the nested compositor, verify capabilities
and target readiness, and exercise plugin-loss recovery. Phase 2 does not load the
plugin or activate Fluid Glass rendering.

Run the bundle step first:

```sh
npm run bundle
npm run verify:runtime
```

The command exits with status 77 and prints `SKIP` when the required nested Wayland
environment is unavailable. A skip is not a passing runtime verification. Failures
retain their relevant compositor output in the command output before temporary files
are removed.
