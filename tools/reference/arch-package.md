# Local Arch development package

The source tree includes a local-snapshot Arch recipe. It declares the Hypr
ecosystem dependencies (`hyprland`, `hyprsunset`, `hyprpaper`, `hyprwire`,
`hyprpicker`, and Quickshell), native search
libraries, Qt Wayland support, the Wayland client library and scanner, Pango for lock-screen preview text, Qt
ShaderTools for the build, and the optional GeoClue location provider. The
Hyprland, hyprsunset, and Quickshell versions are pinned to the current tested
command contracts; do not remove the pins to bypass compatibility review.

This is **not a supported desktop release**. No redistribution license has
been selected in this source tree, and clean-machine installation, upgrade,
removal, and live desktop acceptance are still release requirements. Do not
publish the package as a licensed release without resolving that decision.

From the source root, with edits stopped:

```sh
package_stage=$(mktemp -d /tmp/hyprshelld-arch.XXXXXX)
bash tools/prepare-arch-package.sh "$package_stage"
cd "$package_stage"
makepkg --verifysource
makepkg
```

The staging script includes current uncommitted product files, excludes build
output and Git state, and creates a checksum-pinned local source archive. The
development version includes its content hash; it is not a release number or
an assertion that the snapshot is committed. Existing output directories must
be empty to prevent accidental replacement. The staging script works offline.
`makepkg --verifysource` also needs the pinned Hyprlock and Hyprlogin source
archives. It can fetch missing archives from the URLs in the recipe.

Review the generated `PKGBUILD` before building. Install missing build/check
dependencies separately with your usual package workflow; these commands do
not install dependencies, install HyprShelld, or enable any services. `makepkg`
builds all test targets and runs a focused, non-interactive package check set,
including the staged-install test and extractor isolation checks. It does not
replace the full regression suite, clean-chroot build, or live-session QA.
`--nocheck` is not a supported qualification shortcut: this recipe intentionally
configures the regression targets and requires their check dependencies.

To check notification delivery from a built source tree, run the following command.

```sh
ctest --test-dir build -V -R '^notification-dbus$'
```

The check starts a private D-Bus daemon and sends a notification with libnotify’s
`notify-send`. The packaged helper, `/usr/lib/hyprshelld/hyprshelld-notificationd`,
supports `--bus-address ADDRESS` on a private broker. That mode accepts
application notices and exits if the public name is taken. Ordinary notices
default to five seconds. Critical notices with the default timeout and any
notice with a zero timeout have no expiry timer. Application traffic
has 256 slots independent of the 256 shell slots. A full application list
expires its oldest routine entry to make room for a new notice. If all
entries are critical, the oldest critical entry expires instead. Eligible
expired entries appear in session history when enabled.

The shell target starts `hyprshelld-notificationd.service` with `--shell`.
It requires the running shell and stops with the target, even without a bell.
Its readiness name is `org.hyprshelld.Notifications1`. Only verified senders
may use this private endpoint. The daemon checks installed executables and
user services for senders, the renderer and the managed lock helper. Lock
previews require current permission from Configd.

A second connection offers `org.freedesktop.Notifications` when no program
owns that name or can be activated for it. The service never queues or
displaces a provider. When the name is released it waits five seconds for
the previous provider to return. Neither name has a bus activation descriptor.
A nonempty `HYPRSHELLD_NOTIFICATION_BUS_ADDRESS` suppresses the public claim.
The legacy `--shell-only` argument keeps just the private endpoint.

In an isolated HyprShelld session, start the
helper with the private broker’s address and pass that same address to Bard, Emaild and the lock helper in
`HYPRSHELLD_NOTIFICATION_BUS_ADDRESS`. Point the test application at that
broker with `DBUS_SESSION_BUS_ADDRESS`. When the shell runs Config1 on a
separate broker, give the helper both addresses:

```sh
hyprshelld_notificationd=/usr/lib/hyprshelld/hyprshelld-notificationd
"$hyprshelld_notificationd" --bus-address "$notification_bus_address" \
    --config-bus-address "$DBUS_SESSION_BUS_ADDRESS"
```

Here `notification_bus_address` is the private notification broker, and the
launching shell's `DBUS_SESSION_BUS_ADDRESS` is the broker that hosts Config1.
To route system battery warnings to this private renderer, set
`HYPRSHELLD_NOTIFICATION_BUS_ADDRESS` to the private broker address in configd's
environment too. With this override, all battery warnings stay on the selected broker.

By default, Configd uses another provider already serving the desktop.
Otherwise it requests the notification unit and sends to the verified
`org.hyprshelld.Notifications1` owner. After a definite refusal, it can use
the public owner instead. If delivery still fails, Configd retries after
2 seconds, increasing the interval up to 60 seconds, or when a provider
appears. A successful reply from another provider counts even with ID zero.
Configd does not resend an unanswered call while that receiver remains.
The per-session discharge record suppresses repeat alerts across restarts.
Run `ctest --test-dir build -V -R '^battery-warnings(-dbus)?$'` to check
routing, recovery and opt-out on private test buses.

With one broker, `--bus-address` alone serves both purposes. The history and
lock privacy preferences come from Config1. History defaults off and
the helper clears its in-memory list if it loses the preference service.

Open the Notifications bell on either
display to read active items. The center works with a bar or connected frame.
Dismissing an item sends `NotificationClosed` with reason 2 to its sender.
While the desktop is unlocked, a connected frame shows newly delivered
notifications. After unlocking with Hyprlock, use the bell to read surviving
items. Only a fresh delivery can show a banner. Replacement text for a visible
banner stays on its original output. Expiry or closure retracts the banner. Bard receives plain text directly
from the provider on the private broker.

The package owns its binaries, private helpers, QML modules, systemd user units,
D-Bus activation files, desktop entry, schemas, defaults, and guides beneath
`/usr`. It has no install-time service-start or compositor-reload hook. User
configuration and private search indexes are not package payload. A manually
installed development runtime may already own conflicting paths; resolve its
exact ownership before any later package installation rather than overwriting
files blindly.

The recipe follows the [official PKGBUILD format](https://pacman.archlinux.page/PKGBUILD.5.html).
