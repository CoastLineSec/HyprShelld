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
  `hyprwire-scanner`, hyprpicker 0.4.7 or newer, hyprlock 0.9.6 or newer,
  hypridle 0.1.8 or newer, and Fontconfig (`fontconfig`). CMake requires these runtime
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
WirePlumber (`wireplumber`, including `wpctl`) is optional for lock-screen
volume controls in an existing PipeWire user session.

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

## Optional native lock controls

The ordinary source build can lock with the installed stock Hyprlock, without
the added power and audio controls. To include those controls in a manual
installation, first build the pinned native derivative using the
[native build guide](../packaging/native/README.md). That separate build needs
the upstream native dependencies and CMake 3.27 or newer; the complete Arch
dependency list is in the [package recipe](../packaging/arch/PKGBUILD.in).
The local Arch recipe already builds and includes this derivative.

The native binary must be built for the same action-helper path as HyprShelld.
For example, for a `/usr` installation with `CMAKE_INSTALL_LIBEXECDIR=libexec`,
run these commands from the source root, with the verified archive downloaded
as described in the native guide and a build directory that does not exist:

```sh
bash packaging/native/build-native.sh hyprlock /path/to/v0.9.6.tar.gz /tmp/hsd-native-lock-build
cmake --preset dev -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_INSTALL_LIBEXECDIR=libexec \
  -DHYPRSHELLD_NATIVE_HYPRLOCK=/tmp/hsd-native-lock-build/build/hyprshelld-hyprlock
cmake --build --preset dev
ctest --preset dev
```

These commands build and test only; they do not install, lock the session, or
change login services. For a different installation prefix or libexec directory,
pass the complete eventual `hyprshelld-lock-control` path as the native script's
fourth argument and configure HyprShelld to match. The Arch recipe uses
`/usr/lib/hyprshelld/hyprshelld-lock-control`. CMake rejects a supplied native
artifact whose reported helper path differs from the configured destination.
Do not change the installation prefix only at install time.

The distribution's Hyprlock package remains required for PAM policy and runtime
dependencies. The private binary does not replace it. Building Hyprlogin from
the same guide does not install, publish, or activate a login manager.

## Optional machine-login companion

Ordinary source builds leave `HYPRSHELLD_BUILD_LOGIN` off. The Arch split
package builds both the shell and optional login companion with matching
native artifacts. Use that workflow for package-managed installation and its
guarded removal; a raw CMake install has no package-manager transaction guard.

For source checks only, build the pinned Hyprlogin derivative from the
[native guide](../packaging/native/README.md) using the exact helper path
`/usr/lib/hyprshelld/hyprshelld-lock-control`. It must report both the controls
identity and `hyprshelld-login-v1` startup identity. Configure a separate build:

```sh
cmake -S . -B build/login -G Ninja -DCMAKE_BUILD_TYPE=Debug \
  -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_INSTALL_LIBDIR=lib \
  -DCMAKE_INSTALL_LIBEXECDIR=lib -DBUILD_TESTING=ON \
  -DHYPRSHELLD_BUILD_LOGIN=ON \
  -DHYPRSHELLD_NATIVE_HYPRLOGIN=/path/to/native-login/build/hyprshelld-hyprlogin
cmake --build build/login
ctest --test-dir build/login --output-on-failure -R '^login-'
```

The optional companion intentionally requires `/usr` with libexec under
`/usr/lib`. Its qualified session-launch entrypoint is fixed; per-user or
install-time-relocated machine-login builds are rejected. The ordinary desktop
build continues to support its usual prefixes. The commands above do not
install or activate anything. Actual login testing belongs in a disposable
guest or a deliberately approved local session with recovery access.

Component `Login` contains the companion's private native binary, fixed helpers,
system units, D-Bus/Polkit policy, greeter account definitions and configuration.
It is excluded from the ordinary base install. For staged-file inspection only:

```sh
login_stage=$(mktemp -d /tmp/hyprshelld-login-stage.XXXXXX)
DESTDIR="$login_stage" cmake --install build/login --component Login
```

This writes into the temporary staging directory, not `/usr`. Keep it for
inspection. Administrator enrollment, public appearance publication and
display-manager selection remain separate actions in
[Lock & Login](../docs/lock-login.md#add-the-optional-login-screen).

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
