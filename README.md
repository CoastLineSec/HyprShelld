# HyprShelld

HyprShelld is building a cohesive desktop environment around Hyprland. The
project combines shell surfaces, configuration, system integration, and
essential desktop experiences so users do not have to assemble a complete
desktop from unrelated components.

HyprShelld is in early development and does not yet provide a supported complete
desktop package. The current source includes an installable development runtime,
a floating bar, Searchd-backed Full launcher and compact Search bar surfaces,
automatic
shell colors, `hyprsunset`-backed Night Light, a Settings application for the
bar, launcher, common window appearance, displays, and shell components, and the
supporting services. Appearance uses a validated draft and verified compositor reload.
Display changes use an explicit compositor-takeover step and a timed live test
before they are saved.

User documentation begins in [docs/index.md](docs/index.md).

## Build checks

The current Arch Linux build checks require CMake 3.24 or newer, Ninja, a C++23
compiler, Qt 6.8 or newer, Quickshell 0.3.1, `dbus-run-session`, and systemd 257
or newer with `busctl` and `systemd-analyze`, plus double-conversion, libzip,
SQLite with FTS5/trigram support, poppler-cpp, Exiv2 0.28 or newer, TagLib 2.x,
libattr, libxkbcommon, RE2, and GLib/GIO (`glib2` on Arch Linux) development
packages. On Arch Linux Searchd's private index and bounded document,
media-metadata, and `user.*` attribute extractors use the `sqlite`, `poppler`,
`exiv2`, `taglib`, and `attr` packages. Compositor generation checks require
the pinned Hyprland 0.56.2
executable and the Lua
interpreter/compiler (`lua` and `luac`). Night Light additionally requires
`hyprsunset`, `hyprctl`, and `pgrep`; configure fails if any executable is
missing. On Arch Linux those commands are supplied by the `hyprsunset`,
`hyprland`, and `procps-ng` packages. The current command contract targets
hyprsunset 0.4.0 with Hyprland 0.56.2. The optional `geoclue` package provides
permission-aware current-location schedules, while fixed times and manual
coordinates work without it. Canonical-JSON qualification also requires
Node.js as an independent ECMAScript number-serialization oracle. The build
checks also use `desktop-file-validate` from `desktop-file-utils` and the Python
`jsonschema` package for Draft 2020-12 contract validation.

An [Arch development-package workflow](docs/packaging.md) stages the current
source snapshot into a checksum-pinned `PKGBUILD`, including explicit runtime,
build, check, and optional GeoClue dependencies. It does not install the shell
or enable services. Licensing, clean-machine qualification, and live acceptance
remain release gates; this is not yet a supported desktop package.

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

The Quickshell fixture is a development qualification tool rather than a
product shell. Run it only from an active Wayland session:

```sh
qs --no-duplicate -p tests/quickshell/qualification
```
