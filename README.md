# HyprGlassShell

HyprGlassShell is a Hyprland-first desktop shell built with AGS, Astal, Gnim,
and GTK 4.

The repository currently contains the shell runtime foundation: a canonical
GTK application, output-aware layer-shell surface management, a small local
command interface, and the build and test setup. The user-facing shell is not
complete.

## Development

The Arch-first development environment requires:

- AGS 3 with the Astal GTK 4 and Gnim libraries
- GJS, GTK 4, and gtk4-layer-shell
- Node.js 20 or newer
- npm

Install the JavaScript tooling, then generate the ignored GIR declarations,
AGS/Gnim declaration boundary, and system-package links:

```sh
npm ci
npm run bootstrap
```

Verify the environment and run semantic type-checking, tests, bundling, systemd
validation, and staged-install validation:

```sh
npm run check
```

The bootstrap and verification model is documented in
[`docs/development.md`](docs/development.md).
The configuration, service ownership, Hyprland boundary, and Fluid Glass v2
fallback contract are recorded in
[`docs/architecture/0001-shell-service-foundation.md`](docs/architecture/0001-shell-service-foundation.md).

Start the development build from a Hyprland session:

```sh
./build/hgs
```

The running process accepts a small local lifecycle interface:

```sh
./build/hgs ping
./build/hgs status
./build/hgs quit
```

## Session service

The staged installation includes `hgs.service`, a systemd user service tied to
`graphical-session.target`. It requires a session manager such as UWSM to
publish the active Wayland environment to the user service manager.

To inspect the installation layout without writing to the host system:

```sh
make install DESTDIR=/tmp/hgs-stage
```

Distribution packages can install the same layout with:

```sh
make install DESTDIR="$pkgdir"
```

The install target does not enable or start the user service. Once packaged,
enable it for future graphical sessions:

```sh
systemctl --user enable hgs.service
```

Before installing, inspect the machine for an abandoned Go or Quickshell HGS
installation that could shadow this rewrite:

```sh
npm run preflight:legacy
```

The preflight is read-only. It does not remove an executable, alter a unit, or
change a running service.

## License

No project license has been selected yet. Until a license is added, the
repository does not grant general reuse or redistribution rights.
