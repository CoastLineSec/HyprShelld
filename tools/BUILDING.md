# Building and checking HyprShelld

[Project overview](../README.md) · [User guide](../docs/index.md)

This guide is for building the source and running its checks. It does not
install HyprShelld, start the shell, enable services, or hand it control of
your Hyprland configuration. For an inspectable local Arch package, use the
[snapshot package workflow](../docs/packaging.md).

## Requirements

Use Arch Linux with the dependency versions declared in the
[Arch recipe](../packaging/arch/PKGBUILD.in). Its exact integration pins are
Hyprland 0.56.2, Quickshell 0.3.1, and hyprsunset 0.4.0; do not remove them to
bypass compatibility review. No redistribution license is selected for this
source tree. A local snapshot is not a supported desktop release.

The build and checks require:

- CMake 3.24 or newer, Ninja, a C++23 compiler, and pkg-config (`pkgconf` on Arch).
- Qt 6.8 or newer: Core, DBus, Gui, Network, Qml, Quick, QuickControls2, Test,
  and ShaderTools. Arch provides these through `qt6-base`, `qt6-declarative`,
  and `qt6-shadertools`; `qt6-wayland` supplies native Wayland runtime support.
- Quickshell 0.3.1; systemd/libsystemd 257 or newer, including `busctl` and
  `systemd-analyze`; and `dbus-run-session` from `dbus`.
- double-conversion, libzip, and SQLite with FTS5/trigram support (`sqlite`).
- poppler-cpp 26.08 or newer (`poppler`), Exiv2 0.28 or newer (`exiv2`),
  TagLib 2.0 or newer (`taglib`), and libattr 2.5 or newer (`attr`). These support
  Searchd's bounded document, media-metadata, and user-attribute extractors.
- libxkbcommon 1.0 or newer, RE2 11.0 or newer, and GLib/GIO 2.80 or newer
  (`libxkbcommon`, `re2`, and `glib2`). GIO includes `gio-2.0` and `gio-unix-2.0`.
- Hyprland 0.56.2 and its `hyprctl` command, `hyprland-dialog` from
  `hyprland-guiutils` 0.2.2 or newer, hyprsunset 0.4.0, `pgrep` from
  `procps-ng`, hyprpaper 0.8.4 or newer, Hyprwire 0.3.1 or newer with
  `hyprwire-scanner`, and hyprpicker 0.4.7 or newer. CMake requires these runtime
  commands while configuring, even if their features are disabled in Settings.
  Finding `hyprland-dialog` checks only that the executable is available; it
  does not open or qualify a permission prompt. Read the
  [permission safety guidance](../docs/permissions.md#before-enabling-enforcement)
  before enabling enforcement.
- Python with `jsonschema` (`python-jsonschema`), Node.js (`nodejs`), the Lua
  interpreter/compiler (`lua` and `luac`, from `lua`), and
  `desktop-file-validate` (`desktop-file-utils`). The checks use these for JSON
  schemas, independent number-serialization checks, generated Lua, and desktop
  entry validation.

GeoClue (`geoclue`) is optional for permission-aware current-location schedules.
Fixed-time schedules and manually entered coordinates do not require it.

## Configure, build, and test

Run from the source root:

```sh
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

The preset uses Ninja, a Debug build, enabled tests, and the `build/dev`
directory. It reports output for failing tests. The commands above do not
install anything or enable the shell.

Tests that use private D-Bus sessions need an environment that allows local
Unix sockets. A sandbox refusing those sockets is not evidence of a successful
service test. Follow each test's explicit live/opt-in requirements; automated
checks do not replace real desktop interaction testing.

## Quickshell surface fixture

The [qualification fixture](../tests/quickshell/qualification/README.md) is a
separate development tool, not the product shell. Only run it deliberately
from an active Wayland/Hyprland session: it maps visible surfaces on the desktop.

```sh
qs --no-duplicate -p tests/quickshell/qualification
```

When finished:

```sh
qs kill -p tests/quickshell/qualification
```

The fixture guide describes the input, output, and motion checks. Running the
fixture does not write Hyprland configuration or enable automatic startup.
