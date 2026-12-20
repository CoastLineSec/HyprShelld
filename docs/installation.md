# Installation

[User guide](index.md) · [Getting Started](getting-started.md)

HyprShelld is available here as source and an inspectable local Arch package
recipe. There is no supported desktop release or one-command installer in this
tree. The package's complete clean-machine install, upgrade, and removal cycle
has not been qualified. Use the steps below for a deliberate development
installation, with backups and an existing working desktop.

The manual starts at `docs/index.md` in the matching source checkout, or
`/usr/share/doc/hyprshelld/docs/index.md` after package installation. Open it in
a Markdown viewer. User guides, screenshots, branding, and wallpaper examples
are included for offline reading, with the same relative layout as the source.
Contributor references include their linked source files for offline reading
from the same snapshot. These reference files are not a complete buildable
checkout: instructions that build from source still require the matching
source checkout, not just the installed manual. Links to upstream websites
require an Internet connection.

## Requirements

Use Arch Linux x86-64 and the dependency versions in the
[package recipe](../packaging/arch/PKGBUILD.in). Its exact integration pins are:

| Dependency | Version |
| --- | --- |
| Hyprland, with Lua configuration | 0.57.2 |
| Quickshell | 0.3.2 |
| hyprsunset | 0.4.0 |

Keep your existing Hyprland Lua file on this stack. Display and input discovery
are available on stock 0.57.2. The [managed editor](hyprland.md) requires the
earlier configuration contract and cannot take over this session.

Check that Quickshell was built against the installed Qt patch release before
starting the shell, especially after a Qt update.

```sh
quickshell --version
quickshell --private-check-compat
```

The second command exits successfully without output on a match. If it warns
about different Qt versions, use a matching Quickshell build before testing.
The package checks run this same comparison.

The recipe also requires Qt 6.8 or newer with Wayland support, systemd libraries
257 or newer, hyprpaper 0.8.4 or newer, Hyprwire 0.3.1 or newer, and hyprpicker
0.4.7 or newer, hyprlock 0.9.6 or newer, hypridle 0.1.8 or newer, and Fontconfig.
The Arch package includes Qt WebEngine for formatted email and libxml2 2.14
or newer for filtering message content.
The Arch recipe includes `cryptsetup` and `tpm2-tss`. To use
[Secret Folder](files.md#protect-documents-in-secret-folder), install
`udisks2` and `e2fsprogs` and enable the feature in Files settings.
TPM hardware is optional.
The Power widget uses hyprshutdown 0.1.2 or newer for logout, restart and shutdown.
Install the optional `upower` package for battery and UPS status in the
[Power menu](bar.md#open-the-power-menu) and battery warnings. It also provides
per-battery health details and charge limits on supported hardware in
[Power Settings](settings.md#choose-what-appears-in-the-power-menu).
For system power profiles, use `power-profiles-daemon` or a provider of its
D-Bus interface, such as TuneD with `tuned-ppd`. The selector is independent
of battery reporting and works on desktops as well as laptops.
The recipe builds a private Hyprlock 0.9.6 derivative with the coordinated
[lock-screen controls](lock-login.md#use-the-lock-screen-controls); it does not
replace the distribution's `hyprlock` executable or PAM policy. Installing
HyprShelld does not replace your login manager or enable automatic locking.
Native search libraries are required even when file indexing is
off. Build and check dependencies are listed in the recipe and
[source build guide](../tools/BUILDING.md#requirements).

The Arch desktop package includes [hyprpolkitagent](https://wiki.hypr.land/hypr-ecosystem/user/hyprpolkitagent/).
After the shell starts, a one-time check requests its upstream user service
only when it appears inactive and no other agent is detected or configured.
This leaves existing agents, unit enablement and Polkit rules alone. The
agent follows the graphical session and can stay available when the shell
stops. A failed check does not block startup.

If you manage authentication yourself, mask only the shell's startup check
with `systemctl --user mask hyprshelld-auth-agent.service`. Undo that choice
with `systemctl --user unmask hyprshelld-auth-agent.service` before the next
shell start. Neither command stops a running agent. Check the result in
[Authentication](settings.md#check-graphical-authentication).

The desktop package includes `xdg-desktop-portal`, `xdg-desktop-portal-hyprland`
and `xdg-desktop-portal-gtk`. Hyprland supplies the default portal preference
file. GTK covers requests such as file dialogs and access prompts on the
supported stack. Screen sharing requires PipeWire and a session manager such
as WirePlumber. This does not require changing your audio server. The package
includes `grim` and `slurp` for screenshot and region capture. Existing portal
preferences stay in effect. After signing in, [check screen sharing and
capture](settings.md#check-screen-sharing-and-capture).

HyprShelld uses NetworkManager or standalone iwd for Wi-Fi management.
For [System Monitor](bar.md#monitor-cpu-and-memory) and network statistics,
install the optional `hyprhwmon` package with protocol 2 support and start
its user service with `systemctl --user start hyprhwmon.service`. Connecting
to a network works independently of the monitoring package.

For [memory details](bar.md#inspect-memory-usage), run
`hyprhwmon memory --json`. Check for `reclaimable` and `pressure` under
`memory`. Pressure readings require a kernel that exposes
`/proc/pressure/memory` and a running hyprhwmon version that reports them.

For [storage monitoring](bar.md#monitor-storage), run `hyprhwmon disk --json`
to check drive names, rates and raw capacities. Run `hyprhwmon mounts --json`
for filesystem space. Newer collectors report `drives` for filesystems they
can trace to a whole drive. These readings require no SMART permissions.

For [drive health](bar.md#check-drive-health), use a hyprhwmon service
that advertises `smartCached` and a running UDisks2 service with cached
SMART data. HyprShelld never asks UDisks2 to start, refresh SMART, change
drive settings or request authorization. Without a cached reading, the
drive's activity and filesystem readings remain available. Older collectors
show an update hint when you expand **Drive health**.

For [board temperatures and fan speeds](bar.md#monitor-hardware-sensors),
use a running hyprhwmon service that advertises `boardSensors`. The
panel and its configuration dialog use this request to skip known storage
sensors. The general `sensors` command can query drives, so the shell
does not use it as a fallback. Availability depends on the board, kernel
drivers and readable Linux [hwmon inputs](https://docs.kernel.org/hwmon/sysfs-interface.html).
Dedicated CPU and GPU temperatures appear in their own sections.

For [Top Applications](bar.md#monitor-top-applications), use a running
hyprhwmon service that supports the protocol 2 `applicationUsage` request.
If the panel asks for an update, upgrade hyprhwmon and restart its user
service. Other monitor readings remain available with older versions.
Only window owner process IDs are sent for measurement. The report
contains numeric data without window titles or command lines.

For [GPU readings](bar.md#choose-a-graphics-card), check the installed
collector with `hyprhwmon gpu --json`. The running user service must also
support the sensors you want. Use a build with `gpuPciBus` for individual
board subscriptions and Intel engine counters. Older protocol 2 services can
still report available sensors by GPU model. For NVIDIA cards, install
`nvidia-utils` for `nvidia-smi`. Intel utilization uses readable DRM client
counters. These readings require no change to system performance permissions.

For the optional [virtual machine breakdown](bar.md#see-how-much-cpu-a-virtual-machine-uses),
use a hyprhwmon build with the `vms` module. Run `hyprhwmon vms --json`
to check which libvirt/QEMU scopes the installed binary can read. If the
command works but the widget still asks for an update, check that the
running user service has also been updated.

To manage hotspots and tunnels, install Python with PyGObject. NetworkManager shared connections use dnsmasq. Native hotspot setup uses iwd, systemd-networkd, iw and nftables. Native WireGuard profile management also uses ACL tools.

For Bluetooth controls, install the optional Arch package `bluez` and start
`bluetooth.service`. [Bluetooth settings](settings.md#choose-a-bluetooth-adapter)
and the bar widget both use the adapters reported by that service.

For firewall controls, install the optional `firewalld` package and run its
system service. The HyprShelld package supplies a desktop zone. Choose it in
[Network → Firewall](settings.md#manage-the-firewall) when you want it to apply.
If an already-running firewalld has yet to list the new zone, it becomes
available after the next firewall reload or restart. Optional application prompts use the nftables backend, cgroup v2, iproute2, Python D-Bus and PyGObject. Enable them under **Network → Firewall**.

The [network time switch](time.md#keep-the-clock-synchronized) uses the
computer's existing systemd-recognized clock service. The
[time zone picker](time.md#choose-a-time-zone) uses the installed `tzdata`
rules. [Manual clock correction](time.md#set-the-date-and-time-manually)
is available when the system confirms network time is off. The
[system date and time format](time.md#set-the-system-date-and-time-format)
uses installed UTF-8 locales and systemd-localed. Check [Authentication](settings.md#check-graphical-authentication)
if a time change needs approval and the prompt is missing.
GeoClue is optional
for automatic time zones and location-based schedules. Manual zone selection,
fixed-time schedules and manually entered coordinates work without GeoClue.

To [share the hour format with compatible apps](time.md#share-the-hour-format-with-compatible-apps)
on Arch, install `gsettings-desktop-schemas` and a persistent GSettings backend
such as `dconf`. You can use this feature without the GNOME desktop. If Settings
still reports that the format is unavailable after installation, start a new
desktop session.

Online Accounts requires `libsecret`, OpenSSL and Evolution Data Server's Camel
library for its bounded IMAP/SMTP authentication checks. When connecting an
account, it also needs a persistent Secret Service keyring such as GNOME Keyring. The package does not
create a keyring or change login/PAM settings. Keep an existing compatible
keyring provider rather than running two; see [Online Accounts](online-accounts.md).

Proton connections use optional official companions that you install and manage
separately. On Arch, install the `protonmail-bridge` GUI package for sign-in and
certificate export. Its core dependency installs the canonical executable that
HyprShelld qualifies at `/usr/lib/protonmail/bridge/bridge`; the `/usr/bin`
command is a package symlink and is not used for qualification. HyprShelld
currently qualifies Bridge **3.26.0** and **3.27.0**. Proton Drive uses Proton's
standalone `proton-drive` **0.8.0** executable on the account service's `PATH`.
No Proton Drive package name is declared because this integration has not
established one.
Install and sign in to either companion yourself; HyprShelld never owns its
login, logout, process, cache, keyring entry or update lifecycle. Follow the
[Proton Mail](online-accounts.md#connect-proton-mail-bridge) or
[Proton Drive](online-accounts.md#link-proton-drive-cli) connection guide before
linking one in Settings.

Experimental iCloud Drive is an optional, separately classified connection. It
requires the exact qualified **rclone 1.75.1** executable at `/usr/bin/rclone`;
another version or an executable discovered elsewhere on `PATH` is refused.
HyprShelld does not download or update rclone, sign into it during installation,
or import the user's global rclone configuration or browser cookies. Refresh
Online Accounts after installing or replacing the qualified executable. During an
explicit connection/check it creates isolated transient configuration and cache
state, then keeps the protected reusable session in Secret Service. The initial
feature authorizes bounded Drive service/session validation only—no root
metadata fetch, listing, download, upload,
mount, synchronization, write operation or indexing. Read
[Experimental iCloud Drive](online-accounts.md#connect-experimental-icloud-drive)
before enabling it.

The local package recipe leaves Google, Microsoft, Fastmail and Dropbox browser
sign-in unavailable unless its packager supplies project-owned OAuth client
registration at build time. Dropbox additionally requires its packager to
register the exact fixed IPv4-loopback redirect URI and matching build port; see the
[build guide](../tools/BUILDING.md#configure-build-and-test).
Users cannot repair a missing registration by entering their own account
password or client secret in Settings. Google and
Microsoft first connect an identity; Calendar, Email or Files permission is a
separate, one-service authorization for that same account. Fastmail can add
JMAP Email permission to its identity; Dropbox connects Files only.
Authorizing any of these connections does not start a mail client,
calendar sync, file mount, transfer or indexer. Packagers should follow the
[registration and scope requirements](../tools/BUILDING.md#configure-build-and-test)
and qualify an authorized test account before distributing an enabled build.

Desktop volume controls use `libpulse` with the audio server in your session.
On PipeWire, use `pipewire-pulse`. A session already using PulseAudio can
keep it. For JACK, connect a PulseAudio JACK bridge or a PipeWire JACK
tunnel to expose the desktop endpoints. See [Audio settings](settings.md#customize-audio-devices).

The native lock controls use the running Audio service or, on PipeWire,
WirePlumber’s `wpctl`. The pre-login screen does not access user audio.

Calendard uses Evolution Data Server 3.50 or newer and libical 4.0 or newer for
local calendar storage.
The package includes these libraries, not the Evolution mail application.
Connecting Email does not create a mail cache or start a mail client. WebDAV and
qualified companion Files connections validate bounded root metadata without
creating a mount or sync. Experimental iCloud Drive validates only its protected
service/session and deliberately does not fetch root metadata.
Online calendar sharing additionally needs a compatible HyprShelld-enabled EDS
backend supplied by your distribution or packager. Settings reports an unavailable
backend instead of sending credentials to an incompatible one. Installing the
shell does not silently replace your system's calendar services.
Calendard is available to launch by default; it does not start at sign-in.
Disable it in Settings → Components → Shell Applications without deleting events.

If your distribution packages do not satisfy the recipe, stop and use a
compatible environment. Do not remove version pins, skip dependency checks,
or make a partial Arch downgrade to force installation.

## Build a local package

Use a trusted HyprShelld source checkout. Review its
[recipe](../packaging/arch/PKGBUILD.in), install the declared build and check
dependencies using your usual Arch package workflow, and run these commands
from the source root as your normal user:

```sh
package_stage=$(mktemp -d /tmp/hyprshelld-arch.XXXXXX)
bash tools/prepare-arch-package.sh "$package_stage"
cd "$package_stage"
makepkg --verifysource
makepkg
makepkg --packagelist
```

Keep the source unchanged until the snapshot is prepared. It includes local
uncommitted product changes, not only the last commit. The generated
`PKGBUILD` uses a local archive with a fixed checksum; inspect it before
running `makepkg`. The recipe also downloads and checksum-verifies its pinned
Hyprlock and Hyprlogin sources to build the private native controls and optional
login frontend. The commands above do not install HyprShelld or dependencies,
start services, or change your compositor. Keep package checks enabled.

The last command lists the two package filenames: `hyprshelld` and the optional
`hyprshelld-login` companion. Save the packages and their source
snapshot somewhere durable if you want to keep them; the staging directory is
temporary. See the official [makepkg manual](https://pacman.archlinux.page/makepkg.8.html)
for the build command's options.

No redistribution license has been selected for the project source. Asset
credits do not supply a license for the whole project; do not treat a local
package as a licensed public release.

## Check for an existing installation

Before installing or updating, close Settings and stop any existing HyprShelld
runtime using [Manage HyprShelld](managing.md). Find existing commands and
package ownership:

```sh
type -a hyprshelld-settings
pacman -Q hyprshelld
pacman -Qo /usr/bin/hyprshelld-settings
systemctl --user show hyprshelld-configd.service -p FragmentPath
```

An absent command, package, or unit is normal on a first installation.
A manual copy under `~/.local` or `/usr/local`, a user unit, or a service mask
can take precedence over the package. Resolve that exact earlier installation
using its saved manifest before mixing prefixes. Do not use broad deletion,
blind unmasking, or `pacman --overwrite` to hide a conflict.

## Install the package deliberately

This step changes installed files and may install dependencies. Replace the
example path in both commands with the exact package listed by
`makepkg --packagelist`; do not use a wildcard matching several builds.

```sh
pacman -Qip /absolute/path/to/hyprshelld-package.pkg.tar.zst
sudo pacman -U /absolute/path/to/hyprshelld-package.pkg.tar.zst
```

Review the package information and proposed transaction before confirming.
The package installs beneath `/usr`, including its Settings desktop entry,
systemd user units, and background-service activation files. It has no
install-time shell-start or Hyprland-reload hook. Package operations are
described in the official [pacman manual](https://pacman.archlinux.page/pacman.8.html).

Refresh the user manager's unit definitions:

```sh
systemctl --user daemon-reload
```

This reloads systemd unit files, not Hyprland configuration. Continue with
[First launch](getting-started.md#first-launch) inside your Hyprland session.

## Optional login companion

Install `hyprshelld-login` only if you want HyprShelld to provide the computer's
login screen. It requires the matching HyprShelld package, greetd 0.10.3 and
Polkit. Install the exact companion archive from the same build using your
normal package workflow; review the proposed transaction first. A graphical
Polkit authentication agent must be available in your existing desktop when
you authorize Settings changes. If your desktop does not already provide one,
see the [hyprpolkitagent startup guide](https://wiki.hypr.land/hypr-ecosystem/user/hyprpolkitagent/).
Keep an existing working agent instead of starting a second one. HyprShelld
does not install passwordless administrator rules or replace your current agent.

The package creates a dedicated greeter account and installs a private greetd
configuration. Installation is not activation: it does not overwrite
`/etc/greetd/config.toml`, replace `display-manager.service`, restart your
current login manager or end your session.

Continue in **Settings → Lock & Login** to choose appearance sharing and,
separately, **Use at next boot…**. Read the
[login setup, privacy and restoration instructions](lock-login.md#add-the-optional-login-screen)
before enabling or removing the companion. Preserve a working administrator
recovery console for deliberate login testing. Do not test activation remotely
without another way to recover the machine.

## Source-only and manual installations

To compile and check without installing, use
[Building and checking HyprShelld](../tools/BUILDING.md).

Manual CMake installations are not tracked by pacman. Their installation
prefix, unit location, and QML paths must agree; retain the matching
`install_manifest.txt` and a backup of any files replaced. Changing the prefix
only at install time is not a substitute for configuring and building for it.
There is no generic uninstall script in this tree. Prefer a package-managed
installation when you need package ownership and removal tracking.

## Next

[First launch](getting-started.md#first-launch) · [Update or remove](managing.md) ·
[Installation troubleshooting](troubleshooting.md#installation-and-startup)
