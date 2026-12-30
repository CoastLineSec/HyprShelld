# Building and checking HyprShelld

[Project overview](../README.md) · [User guide](../docs/index.md)

This guide is for building the source and running its checks. It does not
install HyprShelld, start the shell, enable services, or hand it control of
your Hyprland configuration. For an inspectable local Arch package, use the
[snapshot package workflow](../docs/packaging.md).

## Requirements

Use Arch Linux with the dependency versions declared in the
[Arch recipe](../packaging/arch/PKGBUILD.in). Its exact integration pins are
Hyprland 0.57.2, Quickshell 0.3.2, and hyprsunset 0.4.0.
The shell runtime and [managed Lua configuration](../docs/hyprland.md#compositor-compatibility)
have separate compatibility checks. Keep the existing catalog and generation
provenance when updating shell dependencies. No redistribution license is selected for this
source tree. A local snapshot is not a supported desktop release.

The build and checks require:

- CMake 3.24 or newer, Ninja, a C++23 compiler, and pkg-config (`pkgconf` on Arch).
- Calculator uses GMP with its C++ bindings (the `gmp` package and `gmpxx` pkg-config module)
  and MPFR 4.2 or newer (`mpfr`).
- The Arch package also builds private Hyprlock and Hyprlogin binaries. For
  these builds use CMake 3.27 or newer, `hyprwayland-scanner` 0.4.4 or newer,
  `nlohmann-json` 3.11 or newer, `gtest`, and `sdbus-cpp` 2.0 or newer.
  Arch's `sdbus-cpp` supplies the `sdbus-c++` pkg-config module.
- The static C library from `glibc` and the development files from `libseccomp`
  for the temperature converter. Running a conversion also requires bubblewrap,
  unprivileged user namespaces and delegated cgroup v2 CPU, memory and PID
  controllers for the user manager.
- Qt 6.8 or newer: Core, DBus, Gui, Network, Qml, Quick, QuickControls2, Test,
  and ShaderTools. Arch provides these through `qt6-base`, `qt6-declarative`,
  and `qt6-shadertools`; `qt6-wayland` supplies native Wayland runtime support.
- Notepadd uses KDE Frameworks 6 Syntax Highlighting (`syntax-highlighting`)
  for language detection and highlighting in Code Mode.
- Emaild uses libxml2 2.14 or newer to filter HTML. Install a matching
  `qt6-webengine` for formatted mail. The Arch recipe sets
  `-DHYPRSHELLD_REQUIRE_MAIL_RENDERER=ON` to require it. A source build without
  WebEngine uses the plain-text reader. To test this with mismatched Qt
  packages, use `-DCMAKE_DISABLE_FIND_PACKAGE_Qt6WebEngineQuick=ON` in a
  separate build with the renderer requirement off. Keep the WebEngine
  sandbox enabled when testing the renderer.
- Quickshell 0.3.2, systemd 257 or newer with the libsystemd and libudev
  development files, `busctl`, `systemd-analyze`, and `dbus-run-session` from `dbus`.
  Run `quickshell --private-check-compat` to verify that the Qt patch versions
  match. The package tests check both the Quickshell release and Qt match.
- libnl with its generic netlink development files (`libnl-genl-3.0`) for hotspot client isolation.
- double-conversion, libzip, and SQLite with FTS5/trigram support (`sqlite`).
- Evolution Data Server 3.50 or newer (`evolution-data-server`) with
  `libecal-2.0`, `libedataserver-1.2` and `libical-glib` 4.0 or newer for
  Calendard's local event store.
  The Evolution mail application is not required.
- `libpulse` for speaker and microphone controls, including the
  `libpulse-mainloop-glib` pkg-config module. The isolated `audio-dbus`
  test also uses `pipewire`, `pipewire-pulse`, `wireplumber`, `pw-cli`, `pacat` and `pactl`
  with a temporary runtime directory and virtual outputs.
- libcryptsetup 2.6 or newer (`cryptsetup`) for Files. Building with
  `tpm2-tss` enables optional TPM binding. With `swtpm` installed the test
  suite also exercises binding and recovery against disposable TPMs.
- libsecret 0.21 or newer (`libsecret`) for Online Accounts. Runtime
  connections whose credentials are owned by HyprShelld also need a persistent
  Secret Service provider; GNOME Keyring is the reference provider.
  Companion-owned connections such as Proton Drive use the companion's own
  credential store. Building does not install or unlock a keyring.
- OpenSSL 3.0 or newer (`openssl`) for Google/Microsoft identity-token verification
  and Google's proof-of-possession. Pinned jwt-cpp headers and their licenses are included in the
  source; the build does not download authentication libraries.
- poppler-cpp 26.08 or newer (`poppler`), Exiv2 0.28 or newer (`exiv2`),
  TagLib 2.0 or newer (`taglib`), and libattr 2.5 or newer (`attr`). These support
  Searchd's bounded document, media-metadata, and user-attribute extractors.
- libxkbcommon and xkbregistry 1.0 or newer (both in `libxkbcommon`) and
  `xkeyboard-config` for the system keyboard layout registry and previews.
- RE2 11.0 or newer and GLib/GIO 2.80 or newer (`re2` and `glib2`).
  GIO includes `gio-2.0` and `gio-unix-2.0`.
- Hyprland 0.57.2 and its `hyprctl` command, `hyprland-dialog` from
  `hyprland-guiutils` 0.2.2 or newer, hyprsunset 0.4.0, `pgrep` from
  `procps-ng`, hyprpaper 0.8.4 or newer, Hyprwire 0.3.1 or newer with
  `hyprwire-scanner`, hyprpicker 0.4.7 or newer, hyprlock 0.9.6 or newer,
  hypridle 0.1.8 or newer, and Fontconfig (`fontconfig`). CMake requires these runtime
  commands while configuring, even if their features are disabled in Settings.
  Finding `hyprland-dialog` checks only that the executable is available; it
  does not open or qualify a permission prompt. Read the
  [permission safety guidance](../docs/permissions.md#before-enabling-enforcement)
  before enabling enforcement.
- Build with `hyprgraphics` 0.9.0 or newer for Hyprtoolkit button contrast.
  Install `polkit`, `hyprpolkitagent` 0.2.0 or newer and `hyprtoolkit` 0.8.0 or
  newer for the [graphical agent](../docs/settings.md#check-graphical-authentication).
  The user service check uses `ps` from `procps-ng`. Run `hyprtoolkit-sync`
  through CTest so the test uses a private bus and disposable preferences.
- For [screen sharing and capture](../docs/settings.md#check-screen-sharing-and-capture),
  install `xdg-desktop-portal`, `xdg-desktop-portal-hyprland`,
  `xdg-desktop-portal-gtk`, `pipewire`, a PipeWire session manager, `grim` and
  `slurp`. The isolated screen-portal test checks for both capture helpers
  without running either one.
- Install `hyprshutdown` 0.1.2 or newer on the target desktop for the Power widget’s logout, restart and shutdown actions.
- Python with `jsonschema` (`python-jsonschema`), Node.js (`nodejs`), the Lua
  interpreter/compiler (`lua` and `luac`, from `lua`), and
  `desktop-file-validate` (`desktop-file-utils`). The checks use these for JSON
  schemas, independent number-serialization checks, generated Lua, and desktop
  entry validation.

Clock synchronization, manual correction and system time zones use systemd's
`org.freedesktop.timedate1` service and Polkit. The clock switch checks
systemd's `ntp-units.d` provider lists and the time service's unit settings
before requesting a change. No separate NTP implementation is bundled.
Manual correction requests Polkit authorization for the caller's system bus
connection, rechecks the clock, time zone and NTP state, then calls
`SetTime` without a second interactive prompt. The `manual-clock` test
uses private D-Bus services. Test real clock writes only in a disposable VM.
The system date and time format picker reads installed UTF-8 locales using
`/usr/bin/locale -a` from glibc. Settings sends only `LC_TIME` to
`org.freedesktop.locale1.SetLocale` and reads the effective default back,
including when systemd-localed omits an override that matches `LANG`.
The `system-time-locale` test uses a private bus and a temporary locale
inventory. Use a disposable VM to verify changes to a real system default.

Optional 12/24-hour sharing uses GIO and `/usr/bin/gsettings` from `glib2`.
The `config-client` tests compile a temporary schema with
`/usr/bin/glib-compile-schemas` and use isolated keyfile and memory backends.
For an end-to-end check, use a disposable session with its own home, XDG
directories and D-Bus session, `gsettings-desktop-schemas` and `dconf`.
Verify the `org.gnome.desktop.interface` key `clock-format` independently
after opt-in, a format change, an external edit and opt-out.

The `application-themes` check uses Python with PyGObject and dbus-python,
a temporary GSettings keyfile, the installed desktop schemas and GTK portal
metadata. It starts isolated portal peers and never writes session preferences.
For live qualification use a disposable Hyprland session with the GTK Settings
portal and dconf. Check both the portal color scheme and its change signal
while switching between Dark and Light. Confirm Automatic with Desktop selected
only reads the preference, and test restoring both an explicit and an unset key.

Time-zone rules come from `tzdata`. A graphical agent such as `hyprpolkitagent` can
handle interactive authorization. GeoClue (`geoclue`) is optional for automatic
time zones and location-based schedules. The [offline boundary data](../data/timezones/README.md)
is included in the source tree. Normal builds need no map download.
WirePlumber’s `wpctl` provides optional mono control on compatible PipeWire
setups and fallback volume controls for native lock screens. Native PulseAudio
uses the same `libpulse` client as PipeWire’s PulseAudio server.
Proton Email and Files use optional official companions at runtime. Arch's
`protonmail-bridge` package supplies the Bridge core executable. Proton Drive
CLI is distributed by Proton as a standalone executable; no Arch package name
is declared by this project. Neither companion is a build dependency, and the
build does not download, install, start or sign in to one.
Experimental iCloud Drive optionally uses **rclone 1.75.1** at the fixed
canonical path `/usr/bin/rclone`. It is not a build dependency. Another version
or path is deliberately unavailable rather than silently accepted.

## Configure, build, and test

Google account sign-in is disabled when `HYPRSHELLD_GOOGLE_CLIENT_ID` is empty
(the default). A project owner can configure an approved Google **Desktop app**
client using that CMake cache variable and, if required by its registration,
`HYPRSHELLD_GOOGLE_CLIENT_SECRET`. These are public native-client registration
metadata, not a confidential-client security boundary. Do not use another
project's registration or put account tokens, exported credentials files or
personal passwords in either variable. Identity sign-in requests only
`openid email`. A later, explicit authorization for one service requests the
same identity scopes plus exactly one of these permissions:

| Service | Google scope |
| --- | --- |
| Calendar | `https://www.googleapis.com/auth/calendar` |
| Email | `https://www.googleapis.com/auth/gmail.modify` |
| Files | `https://www.googleapis.com/auth/drive` |

Register and qualify the required Google API access and consent-screen policy
for the services the build offers. The flow uses a system browser, PKCE and an
ephemeral `127.0.0.1` loopback callback at `/oauth2/callback`; a service grant
must resolve to the saved Google identity. Changing the client registration
makes existing Google connections unavailable for checking or reconnection
under that build; local removal remains possible.

Dependency and isolated fixture checks do not establish Google consent, MFA or
real refresh-token interoperability. Qualify an owner-authorized registration
and test account before distributing a Google-enabled build. Building does not
register a client, open a browser or contact Google.

Microsoft sign-in defaults to unavailable when `HYPRSHELLD_MICROSOFT_CLIENT_ID`
is empty. Supply a project-owned application's canonical lowercase UUID only
after configuring a **Mobile and desktop applications** public native client,
supporting personal Microsoft accounts and accounts in any organizational
directory (`AzureADandPersonalMicrosoftAccount`). Register the system-browser
redirect `http://localhost/hyprshelld/microsoft`; the runtime port is ephemeral.
This is not a web/SPA client and has no client secret. Identity sign-in requests
`openid profile email offline_access`. An explicit authorization for one
service adds the corresponding delegated Microsoft Graph permission:

| Service | Microsoft Graph scopes added to identity sign-in |
| --- | --- |
| Calendar | `Calendars.ReadWrite` |
| Email | `Mail.ReadWrite` and `Mail.Send` |
| Files | `Files.ReadWrite` |

Do not replace these with Graph `User.Read` or `.default`, and do not request
all three service families in one authorization. The same subject and verified
tenant must survive the service authorization and renewal.
See Microsoft's [native client configuration](https://learn.microsoft.com/en-us/entra/identity-platform/scenario-desktop-app-configuration)
and [redirect URI rules](https://learn.microsoft.com/en-us/entra/identity-platform/reply-url).

The Microsoft adapter uses the global-cloud common authority for sign-in and
the verified tenant for renewal. National clouds, B2C policies, custom signing
keys and organization/device enrollment are not supported by this adapter.
An organization's consent or Conditional Access policy can refuse the flow.
Qualify both personal and authorized work/school test accounts, MFA, renewal
and removal before distributing a Microsoft-enabled build. Synthetic tests do
not prove registration, policy or real-provider interoperability. Changing the
client ID blocks checking/reconnecting old connections; local removal remains
available. Building neither registers the application nor contacts Microsoft.

Fastmail browser account sign-in defaults to unavailable when `HYPRSHELLD_FASTMAIL_CLIENT_ID`
is empty. Fastmail registers native clients manually; use its
[developer registration instructions](https://www.fastmail.com/dev/#registration)
with a project-owned app identity. Identity sign-in uses only
`urn:ietf:params:jmap:core`; explicit Email authorization requests exactly
`urn:ietf:params:jmap:core`, `urn:ietf:params:jmap:mail` and
`urn:ietf:params:jmap:submission`.
Register `http://localhost/hyprshelld/fastmail`. The documented native exception
allows the runtime `127.0.0.1` address and ephemeral port. There is no client
secret, embedded password or personal API-token fallback. No Fastmail Calendar
or Files OAuth authorization is offered.

The adapter verifies the HTTPS JMAP session's single personal account ID, not
an OIDC identity or a verified email address. Zero or multiple personal accounts
are refused rather than guessed. Qualify this core-only session shape with an
authorized test account after registration. Every Fastmail renewal rotates the
refresh credential: interrupted or unconfirmed renewal requires browser
reconnection. An old credential is never replayed automatically. Registration,
browser/MFA, rotation and later-login checks are manual acceptance gates, not
proven by synthetic fixtures.

CalDAV calendar connections for iCloud, Yahoo, Fastmail and custom HTTPS servers
do not require OAuth app registration. Existing Nextcloud accounts can explicitly
validate DAV access with their retained app password. These adapters discover
calendar collection metadata only. Separate, explicit calendar sharing publishes
managed EDS sources through Accountsd; discovery alone never enables it.
Fastmail's calendar app password is separate from the JMAP
OAuth connection and does not bypass that registration. Qualify endpoint
discovery, provider plan eligibility, app-password creation/revocation and
same-principal reconnect with authorized accounts before claiming live-provider
support. See [Online Accounts](../docs/online-accounts.md).

Dropbox Files is unavailable when `HYPRSHELLD_DROPBOX_CLIENT_ID` is empty.
Use a project-owned native OAuth app key and register the exact redirect URI
`http://127.0.0.1:53682/hyprshelld/dropbox` in the Dropbox App Console for
the default build. If that port is unsuitable, configure
`HYPRSHELLD_DROPBOX_REDIRECT_PORT` to a fixed value from 1024 through 65535
and register `http://127.0.0.1:<configured-port>/hyprshelld/dropbox` instead.
The registered URI must match the build, including the port and path; Dropbox
does not accept a wildcard or arbitrary ephemeral port. If the chosen local
port is occupied, authorization fails with `callback-unavailable` rather than
switching to an unregistered redirect. The app must permit exactly
`account_info.read`,
`files.metadata.read`, `files.content.read` and `files.content.write`. The
system-browser authorization-code flow uses PKCE and requests offline access:
short-lived access tokens are paired with a refresh credential. There is no
client secret, long-lived access-token fallback, file transfer or sync job.
The account identity and root namespace are checked before a Files connection
is saved; changing the app key prevents checking/reconnecting old grants, but
local removal remains available. Qualify the registered redirect, consent,
refresh and same-account reconnect with an owner-authorized test account before
distributing a Dropbox-enabled build. See Dropbox's
[OAuth guide](https://developers.dropbox.com/oauth-guide) and
[port-matching clarification](https://community.dropbox.com/en/discussion/717835/api-redirect-uri-allow-multiple-ports-on-localhost).
Synthetic fixtures do not prove live-provider interoperability; building never
registers an app or contacts Dropbox.

Proton companion integrations do not use OAuth registration in HyprShelld.
They attach to sessions created and owned by the separately installed official
applications:

- Proton Mail checks for final Bridge releases **3.26.0 to below 4.0.0** at the fixed canonical
  path `/usr/lib/protonmail/bridge/bridge`. The Arch optional dependency remains
  the `protonmail-bridge` GUI package because users need its sign-in and
  certificate-export interface; it supplies the core through its packaged
  dependency. Arch's `/usr/bin/protonmail-bridge-core` entry is a symbolic link
  to the canonical binary and is intentionally not used for qualification.
  Accountsd qualifies the executable with `--version`, then probes only the
  user-entered Bridge IMAP and SMTP endpoints on numeric IPv4 loopback. Both
  endpoints require TLS and the same exact SHA-256 certificate pin. The single
  retained secret is Bridge's generated local mail password, not a Proton
  password, two-factor code or cloud token.
- Proton Drive accepts only official CLI **0.8.0**. It resolves the real
  `proton-drive` executable from Accountsd's `PATH`, rejects a symbolic link or
  an executable/directory chain writable by another user, and rechecks the
  executable identity for every operation. It runs exactly `version` followed
  by `filesystem info /my-files --json` in a sanitized environment with the OS
  keychain credential store. It retains only the root resource identifier and
  bounded display metadata; it never copies the CLI token, lists children,
  transfers files, creates a mount or enables synchronization/indexing.

Drive CLI 0.8.0 has one current-user credential slot, recorded as
`auth-session`. A saved Drive connection is bound to that slot's root resource,
not to a verified person identity. Bridge mailbox identities and Drive roots
therefore remain separate account records even if the user chose the same
Proton account in both applications. Accountsd never invokes either companion's
login or logout flow, starts or stops its process, deletes its cache/keyring
state, or revokes its remote session. Disconnect/remove deletes only HyprShelld's
own Bridge secret and metadata or Drive reference. A changed Drive root requires
removing the old entry before adding the new one.

The companion tests use controlled executables. The production Camel probe is
also exercised against loopback-only implicit-TLS and mandatory-STARTTLS
fixtures, including an exact self-signed certificate pin, changed certificate,
missing STARTTLS and rejected authentication. Together these tests verify exact
command bounds, closed version admission, mail transport policy, identity
continuity, cancellation and local removal semantics. They do not prove a real
Proton login, Bridge release, Drive keyring session or provider interoperability.
Qualify both supported companions with an authorized account before describing
a distributed build as live-provider tested. The end-user
[Bridge](../docs/online-accounts.md#connect-proton-mail-bridge) and
[Drive CLI](../docs/online-accounts.md#link-proton-drive-cli) instructions cover
the separately owned sign-in steps.

Experimental iCloud Drive is not an official companion and does not use Apple's
OAuth registration. Accountsd qualifies only `/usr/bin/rclone` version
**1.75.1**, including its file identity and non-writable owner/directory chain.
It invokes a closed command sequence in a private transient directory with an
isolated config and cache. That directory must be beneath a descriptor-verified,
owner-only `XDG_RUNTIME_DIR` on tmpfs; there is no `/tmp` or persistent-path
fallback. Stale unlocked operation directories are removed with bounded,
same-device, no-follow cleanup, while an active lease is preserved. This is a
no-persistent-filesystem-path claim, not a no-disk claim: tmpfs may be swapped.
Apple Account passwords and verification replies use private process input,
never argv, environment variables, logs or D-Bus
broadcasts. Settings-to-accountsd method inputs still cross the per-user session
bus and therefore share the graphical session's same-UID trust boundary; this
experimental flow is not a sandbox against a malicious same-user process. The
user's global rclone config, browser cookies and environment
overrides are neither read nor imported. The captured configuration is bounded
secret session state and is stored only in Secret Service after the Apple
password and rclone's reversible obscured form have been removed; the metadata
registry retains a random opaque connection identifier and the explicit
retention choice; only the private vault envelope keeps the account-binding
hash used to reject cross-account replay. An opted-in primary password is
stored in a separate Secret Service item and may be consumed only by an
explicit reconnect, never by a routine check.

The current adapter authorizes only `drive-service-validation`. The qualified
probe initializes the Drive backend/service but deliberately does not fetch or
claim Drive root metadata. It must not add generic
rclone command execution, RC service access, file listing, transfer, write,
mount, sync or indexing as a convenience. Primary-password retention is opt-in.
Advanced Data Protection approval and Apple terms remain user actions in
Apple's own interface; unsupported security-key flows and unrecognized prompts
fail closed. A non-interactive check may refresh protected session state but
must never begin a challenge flow. Synthetic adapter tests prove process and
schema boundaries, not Apple interoperability. Before distributing the feature,
qualify initial sign-in, trusted-device 2FA, Advanced Data Protection web
approval, trust expiry, reconnect, local disconnect and provider rate limiting
with an owner-authorized test account. See the
[end-user limitations](../docs/online-accounts.md#connect-experimental-icloud-drive).

Connected sharing requires the actual EDS CalDAV backend to implement the
[managed calendar protocol](../packaging/eds/README.md). Stock EDS remains usable
for local Calendard; its version number alone does not qualify online sharing.
The normal build does not patch or replace the installed EDS libraries/services.
The maintained EDS 3.60.2 patch and isolated verification recipe are supplied for
packagers, who must qualify and deploy a compatible dependency explicitly.

The native `hyprshelld-credentials` EDS module only wakes Accountsd for an exact
source UID. It cannot prompt, store passwords, or return credentials to another
calendar application. Its installation directory defaults to libedataserver's
`credentialmoduledir`; cross/distribution builds can set
`HYPRSHELLD_EDS_CREDENTIAL_MODULE_DIR` to the target EDS directory. Replacing that
module alone does not provide the backend protocol. Accountsd supplies transient
credentials directly to a capability-qualified EDS source after validating its
saved binding and current sharing grant.

These registration values configure the account service at build time, not
Settings or a user's credentials. The local Arch recipe defaults to unregistered
OAuth providers; a project packager must explicitly add the approved CMake
registration values to its configure invocation when preparing an enabled build.
Changing registrations does not migrate existing grants. Keep the matching
registration for checks/reconnection; local removal remains available.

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

Connected-calendar checks are opt-in. First build and qualify the private EDS
dependency with [its recipe](../packaging/eds/README.md), then configure
`HYPRSHELLD_TEST_EDS_BUILD` to that output's `build` directory. Rebuild the project
and run `ctest --test-dir build/dev -R 'accounts-calendar-isolated|calendar-connected-isolated'`.
These checks use synthetic TLS calendars, a fake credential vault and private
EDS/D-Bus processes. They verify the actual loaded credential module and backend;
they do not use a personal account or activate installed desktop services.
The manual `tests/calendar_connected_test.py --stock-backend` negative mode
requires matching installed/private EDS versions and unqualified installed EDS
services. It runs those services on a private bus with temporary data, verifies
their loaded libraries, and checks refusal, zero background credential reads
and no authenticated requests. It never activates the host's EDS services.

### Optional Nextcloud Notes check

`notepadd-nextcloud-live` skips by default. It runs two independent editor
stores and sync engines against the real Notes API. The test supplies the
account grant and credentials directly to the provider. It does not exercise
desktop sign-in, the keyring or the user interface.

Use an isolated Nextcloud instance with Notes enabled, an empty disposable
user account and two distinct app passwords for that user. The test creates,
changes and deletes notes. It refuses to start with a nonempty collection.
If interrupted, discard the test account and start with a fresh one.

1. Build `hyprshelld-notepadd-nextcloud-live-test` in the configured build.
2. Set `HYPRSHELLD_NOTES_TEST_URL` to the HTTPS installation root on
   `127.0.0.1`, including the port and any installation path. Set
   `HYPRSHELLD_NOTES_TEST_CA` to the PEM certificate for the test issuer.
   The server certificate must cover the loopback IP.
3. Run `build/dev/tests/hyprshelld-notepadd-nextcloud-live-test` directly
   from the test harness. Pipe a single line of JSON to its standard input
   with string fields `user`, `password` and `secondPassword`. To check
   rejected access, also pass `revokedPassword` for a third app password
   already revoked on that instance. Keep credentials out of arguments,
   shell history and logs.

The test interrupts delivery of one successful create response and restarts
the editor before reconciling. Check for both a passing result and an empty
server collection at the end.

### Optional Fastmail and Apple Notes check

The `fastmail-notes-imap` and `fastmail-notes-content` tests use synthetic
protocol and MIME data. The separate observer below requires Python 3 and
Zenity on a Linux desktop, a disposable IMAP-capable Fastmail account,
Fastmail web and an Apple Notes client. Use a separate temporary
[Mail app password](https://www.fastmail.help/hc/en-us/articles/360058752854-App-passwords)
for the observer. Mail access can cover the whole account. Keep it out of
shell arguments, logs and chat. Revoke it after the trial.

1. Generate a fresh marker and use it in the first line of each test note.

   ```sh
   marker=$(python3 -c 'import secrets; print("HSN-" + secrets.token_hex(4).upper())')
   printf '%s\n' "$marker"
   ```

2. On iPhone, check **Settings → Apps → Notes → Notes Accounts**. Turn
   on **Notes** for the test account. If it is missing, follow Fastmail's
   [iOS account setup](https://www.fastmail.com/help/articles/360058752914/set-up-ios-devices-manually/)
   using a separate app password. In Apple Notes, navigate to **Folders**
   and create three unpinned notes directly under **Fastmail**. Leave
   existing iCloud and local notes alone.
   Use the marker, one space and the exact suffix below for each title.
   Start each body on a new line. Keep the samples nonsensitive.

   | Suffix | Body |
   | --- | --- |
   | `rich` | Type `Café bold italic`. Apply bold and italic to the corresponding words. |
   | `image` | Type `Picture` and add a small image. |
   | `edits` | Type `Original`. Keep a separate copy of the starting text. |

3. Wait for Fastmail web to show them. Check formatting, the image and
   whether the clients allow editing. Keep unavailable controls in the
   results. If a feature is unavailable, create the text sample anyway.
   Run the observer from the source root.

   ```sh
   python3 -B tests/fastmail_notes_live.py --marker "$marker"
   ```

4. Enter the test address and temporary app password only in the local
   dialog. Leave it open between observations. Choose **Check again**
   after each change has synced. Start with a second unchanged reading.
   Pin and unpin the rich note in Fastmail, then in Apple Notes if offered.
   Compare each UI independently with the IMAP flags. A flag by itself
   cannot establish what either app displays.
5. On the disposable edits note only, take the phone offline and append
   `Phone edit`. In Fastmail web, append `Web edit` to the same starting
   version and save. Observe the server before reconnecting the phone.
   Reconnect, wait for both clients, then observe again after reopening
   both apps. Check for both phrases, duplicates, replacement or loss.
   Compare the untouched rich and image controls throughout. For another
   edit order, start a separate trial with a fresh marker.
6. Choose **Finish** and revoke the observer's password. Avoid moving the
   samples to iCloud or reorganizing the Notes folder in a mail client.

The observer uses TLS to Fastmail, opens Notes with IMAP `EXAMINE`, checks
candidate subject headers and reads only the three exact titles with
`BODY.PEEK`. It excludes messages marked for deletion.
It limits the search to 16 results, 8 MiB each and 32 MiB total. It never
renders content, opens attachments or requests a server change. Comparisons
cover the original wire bytes, decoded MIME parts and embedded images in
memory. The report lists only test labels, recognized sample phrases,
counts and comparison results. Each comparison refers to zero-based
positions in the corresponding observation lists. Check identity and
byte retention on the same copy. Text markers come from the preferred
HTML body or its plain-text fallback. Confirm appearance in the clients.
A missing record does not establish deletion. This check provides no
Fastmail write support in Notepadd.

### Optional worker qualification

The worker fixtures exercise one fixed offline calculation in a disposable
HyprShelld session. On Arch, these test targets use the headers from
`libseccomp` and the static C library from `glibc`.

```sh
cmake --preset dev -DHYPRSHELLD_BUILD_WORKER_QUALIFICATION=ON
cmake --build --preset dev --target hyprshelld-worker-runner hyprshelld-worker-calculation
ctest --test-dir build/dev --output-on-failure -R '^worker-controller$'
```

The fixtures stay in the build tree. For a native run, use a disposable
session with its own user manager, bubblewrap, unprivileged user namespaces,
seccomp, Python D-Bus and PyGObject. The user manager needs delegated cgroup v2
CPU, memory and PID controllers. [Guest procedure](../tests/worker-sandbox/README.md)

## Shared controls in shell surfaces and apps

Import `HyprShelld.UI` and `HyprShelld.Client` in each first-party window or
shell host. Bind the providers once at the root, as Settings, Calendar and
Email do.

```qml
Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
```

Use the shared controls in `HyprShelld.UI` for interactive elements. For
example, `ShellButton`, `ShellSwitch`, `ShellComboBox` and `ShellTextField`
retain the Qt Quick Controls API and follow the saved style as it changes.
`ShellChoice` presents short alternatives and emits `activated(index)`. Bind
`currentIndex` to the confirmed value. Use `ControlMetrics` and `ShellTheme`
for custom interactive shapes. Keep panel geometry independent of the style.

Run `qml-control-styles-basic` and `qml-control-style-picker-basic` with
CTest when adding a control. Check that changing styles preserves selection,
focus, unsaved text, keyboard operation and mirrored layout.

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
