# HyprShelld D-Bus Contracts

The XML files in this directory are the machine-readable authority for
HyprShelld's public per-user D-Bus interfaces. Generated Qt bindings and
contract tests lock their wire signatures. A bounded client that decodes a
reply manually must still match the authoritative XML exactly and reject any
different types, field counts, or ordering.

| Service | Bus name | Object path | Interface |
| --- | --- | --- | --- |
| Coordinator | `org.hyprshelld.Coordinator1` | `/org/hyprshelld/Coordinator1` | `org.hyprshelld.Coordinator1` |
| Audio | `org.hyprshelld.Audio1` | `/org/hyprshelld/Audio1` | `org.hyprshelld.Audio1` |
| Microphone | `org.hyprshelld.Audio1` | `/org/hyprshelld/Microphone1` | `org.hyprshelld.Microphone1` |
| System Tray | `org.hyprshelld.Tray1` | `/org/hyprshelld/Tray1` | `org.hyprshelld.Tray1` |
| Component runtime | `org.hyprshelld.Coordinator1` | `/org/hyprshelld/Coordinator1/Components` | `org.hyprshelld.ComponentRuntime1` |
| Unit converter | `org.hyprshelld.Coordinator1` | `/org/hyprshelld/Coordinator1/UnitConverter` | `org.hyprshelld.UnitConverter1` |
| Widget permissions | `org.hyprshelld.Coordinator1` | `/org/hyprshelld/Coordinator1/PluginPermissions` | `org.hyprshelld.PluginPermissions1` |
| Automatic-locking runtime | `org.hyprshelld.Coordinator1` | `/org/hyprshelld/Coordinator1/IdleLock` | `org.hyprshelld.IdleLock1` |
| Configuration | `org.hyprshelld.Config1` | `/org/hyprshelld/Config1` | `org.hyprshelld.Config1` |
| Online accounts | `org.hyprshelld.Accounts1` | `/org/hyprshelld/Accounts1` | `org.hyprshelld.Accounts1` |
| Email engine | `org.hyprshelld.Email1` | `/org/hyprshelld/Email1` | `org.hyprshelld.Email1` |
| Component configuration | `org.hyprshelld.Config1` | `/org/hyprshelld/Config1/Components` | `org.hyprshelld.ComponentConfig1` |
| Component manager | `org.hyprshelld.ComponentManager1` | `/org/hyprshelld/ComponentManager1` | `org.hyprshelld.ComponentManager1` |
| Searchd providers and activation | `org.hyprshelld.Search1` | `/org/hyprshelld/Search1` | `org.hyprshelld.Search1` |
| Compositor configuration (dormant v2 contract) | `org.hyprshelld.Compositor1` | `/org/hyprshelld/Compositor2` | `org.hyprshelld.Compositor2` |
| Compositor configuration (current runtime) | `org.hyprshelld.Compositor1` | `/org/hyprshelld/Compositor1` | `org.hyprshelld.Compositor1` |

All services use the session bus. Configuration, compositor configuration, and
the component manager may be D-Bus activated so Settings can remain independent
when the shell target is stopped. Settings treats an absent coordinator bus
name as coordinator unavailability.

Searchd is a separately owned, D-Bus-activatable session service and owns the
Search1 interface. Its systemd user unit belongs to `hyprshelld.target`, while
Settings and other independent clients can activate it through the installed
session-bus service file when the shell target is stopped.

## Audio

`hyprshelld-audiod.service` follows the current default output through
libpulse. It starts with the shell and has no D-Bus activation file. The
session interface exposes output availability, percent, mute, output
devices and an on-demand application playback mixer.

`GetState() → (bub)` reports availability, the loudest channel as an integer
percentage and mute. When unavailable the reply is `false, 0, false`.
`StateChanged(bubb)` carries the same fields and a feedback flag. An output
change or loss cancels feedback even if the new output has identical levels.
Only changes on the same available output request feedback. Clients must
discard stale replies and state from a previous service owner.

`GetOutputs() → (as, as, s)` returns parallel lists of opaque tokens and
plain display labels, then the selected token or an empty string when no
default is confirmed. A snapshot contains at most 128 outputs. Labels are
limited to 96 UTF-16 code units. Tokens expire when a device disappears,
the backend reconnects or the service owner changes. Clients must refresh
on `OutputsChanged()` and discard replies superseded by a newer signal.

`SetDefaultOutput(s)` accepts a current token and succeeds after the server
reports that output as the default. `OutputsChanged()` may precede the
reply. Use the confirmed default to mark the selection. A stale token
returns `InvalidArgs` and a failed switch returns `Failed`. Do not retry a
switch automatically. Volume and mute requests that refer to an old
output are discarded when the route changes.

`SetVolume(u)` accepts 0 through the current output maximum (initially 100%). `AdjustVolume(i)` takes a nonzero delta
from −100 through 100. Both preserve channel proportions and mute state.
Readings can exceed 100 when another mixer applies gain. A positive step
at or above the configured maximum leaves the output unchanged. `SetMuted(b)` and `ToggleMute()`
leave the saved level alone. Writes are serialized against the selected
output. Requests fail on output loss or replacement and are never replayed
after reconnect. Invalid arguments return `InvalidArgs`, a full pending
queue returns `LimitsExceeded` and unavailable outputs return `Failed`.

`GetPlaybackApplications() → (as, as, au, ab)` lists up to 128 groups
of writable playback streams. The parallel arrays contain opaque live
tokens, plain application names, loudest channel percentages and all-muted
flags. The Applications view refreshes on `PlaybackApplicationsChanged()`.
Groups use application ID, or sound-server client identity when no usable
ID exists. Tokens expire on removal of the last member or reconnection.
The interface excludes capture activity and media titles.

`SetApplicationVolume(su)` accepts a group token and 0–100%.
`SetApplicationMuted(sb)` sets mute explicitly. Each request targets
streams present for that group when the request was accepted. On error,
refresh to read the observed state, including any partial change.

Both device interfaces provide `GetDecibels() → (bd)` and
`DecibelsChanged(bd)`. The boolean identifies a device with a known dB
scale. The double gives its loudest channel's gain relative to normal,
including negative infinity at zero. Mute is independent. Disregard the
double when the boolean is false. Changes below a whole percentage point
can update this reading. Clients can display the existing percentage when
an older service or a device lacks this information.

### Audio device settings

Both device interfaces expose `GetDeviceSettings() → aa{sv}` with token,
originalName, alias, hidden, selected, virtualDevice and maximum. These
rows include hidden devices. The ordinary pickers omit filtered rows but
continue to return the active token even when its row is hidden.
`SetDeviceAlias(ss)` and `SetDeviceHidden(sb)` accept a live token from
the same interface. Refresh on `DeviceSettingsChanged()`.

Audio1 also exposes `GetServerName() → s` (empty when disconnected),
`GetOutputMaximum() → u`, `SetOutputMaximum(su)`, `GetShowVirtualDevices() → b`
and `SetShowVirtualDevices(b)`. Output limits range from 100 to 200 in
increments of five. `GetCards() → aa{sv}` reports reversible card profiles
as token, label and disabled. Use `SetCardEnabled(sb)` after confirming a
whole-card change and refresh on `CardsChanged()`. `GetMono() → (bb)` reports
support and observed state. `SetMono(b)` requests a change and
`MonoChanged()` invalidates cached readings.

## Microphone

The supervised audio service also hosts `org.hyprshelld.Microphone1`.
`GetInputs() → (as, as, s)` returns tokens, labels and the confirmed
default capture input. Output monitors are excluded. The service opens
control connections only. Microphone controls expose input device metadata
without capturing samples or enumerating recording clients.

`GetState() → (bub)` reports availability, gain and mute. Clients refresh
on `InputsChanged()` and observe gain and mute through `StateChanged(bubb)`.
The input tokens, selection confirmation and error handling follow the
Audio interface's device rules. Each interface has its own tokens and
request queue.

`SetGain(u)` and `AdjustGain(i)` preserve mute and channel balance. Only
`SetMuted(b)` and `ToggleMute()` can explicitly unmute the default input.
When `SetDefaultInput(s)` switches from a muted microphone, the service
confirms the destination is muted before asking the server to switch. If
routing fails after the destination has been muted, it remains muted.

## System Tray

The coordinator starts `hyprshelld-trayd.service` while a renderer owns
`org.hyprshelld.TrayRenderer1` on the session bus. One connection owns this
role across outputs. The role is a demand signal and does not authenticate
an executable. Like other names on the session bus, it can be claimed by a
process in that session when unowned. There is no D-Bus activation file.
Releasing the role stops the host. An atomic transfer keeps the host running
and transfers access to the new owner.

Only the current renderer connection can call the methods on this interface.
`ItemsChanged` carries no data. Subscribe before reading, then refresh the
snapshot on changes and discard it when the service owner changes.
`GetItems` returns an `a{sv}` keyed by opaque registration token. Each value
is another `a{sv}` with these fields.

| Field | Type | Meaning |
| --- | --- | --- |
| `Id` | `s` | Exact application identifier, validated as a Config1 tray ID. Registrations can share it. |
| `Title` | `s` | Plain text, at most 512 UTF-16 units |
| `IconName` | `s` | Theme icon name, empty for unsupported names, paths and URLs |
| `IconPng` | `ay` | Optional icon pixels re-encoded as PNG, at most 96 × 96 pixels and 65,536 bytes |
| `ToolTip` | `s` | Plain text, at most 1,024 UTF-16 units |
| `HasMenu` | `b` | The item exports a DBusMenu |
| `ItemIsMenu` | `b` | The item requests a menu on primary activation |
| `Status` | `s` | `Active`, `Passive` or `NeedsAttention` |
| `Position` | `i` | Zero-based order among ready items |

Treat application strings as untrusted plain text. Never persist a token or
use `Id` to route an action. `Activate(token, x, y)` forwards a primary click
in screen coordinates to the original unique owner and object path. Success
means the call was queued. Missing, obsolete and menu-only targets return
`org.freedesktop.DBus.Error.InvalidArgs`. Other callers get
`org.freedesktop.DBus.Error.AccessDenied`.

Attention artwork takes precedence when available. For a menu-only click
or a context click, request `GetMenu(token, 0)` if `HasMenu` is true.
Otherwise `ContextMenu(token, x, y)` asks the application to show its own
menu at the screen coordinates.

`GetMenu(token, parentId)` fetches one level asynchronously. The returned
map contains an opaque `Revision` string and `Entries` (`av`), up to 128
visible rows. Each row is an `a{sv}` with `Id` (`i`), `Label` (`s`, up to
512 UTF-16 units), `Enabled`, `Separator` and `HasChildren` (`b`), `ToggleType`
(`s`, empty, `radio` or `checkmark`) and `ToggleState` (`i`, −1, 0 or 1).
Use an enabled submenu's `Id` as the next `parentId` or request a parent
from the current path to go back. The path can contain up to 16 levels.

`ActivateMenuItem(token, revision, id)` accepts only an enabled leaf in
the current page and consumes the revision. A new page request, an
application menu change or re-registration invalidates the old revision.
`MenuChanged(token)` goes to the renderer. Refresh or close the affected
page and discard menu state when the item or service disappears.

The host joins the existing `org.kde.StatusNotifierWatcher` or provides it
at `/StatusNotifierWatcher` if unowned. Local registration accepts a sender's
object path or its own service name with the default `/StatusNotifierItem`
path. Discovery is limited to 128 registrations, 32 per unique owner.
Applications need to register again after the watcher is replaced.

## Online accounts

Accounts1 is independently D-Bus activated by Settings and belongs to the
graphical session, not the shell target. It owns account identity metadata and
Nextcloud and registration-gated Google/Microsoft/Fastmail browser authentication. Credentials remain in the persistent Secret
Service vault; public snapshots and Config1 receive no credentials. App-password
entry in Settings is transient and cleared on submission or dismissal, never
populated from the retained vault.
Reading account metadata does not unlock the vault or initiate discovery.
Previously enabled calendar sharing can continue independently in the background.
Reading a retained account reports `saved`, not a fresh connection.

Clients supply an opaque UUID for every operation. `AuthorizationRequired`,
`ICloudDriveChallenge`, and `OperationFinished` are sent only to the initiating
D-Bus unique name.
`SnapshotChanged` broadcasts bounded, non-secret account metadata. Only an
operation's owner can cancel it. Losing that owner cancels uncommitted sign-in
and validation; a persisted removal continues independently. Removal deletes
this application's local credentials, not the provider account or remote grant.
Pending credential cleanup is retained and shown explicitly until successful.

Application consumers must also follow the
[Online Accounts consumer contract](../../tools/reference/online-accounts-consumer-contract.md).
In particular, a parsed snapshot is authoritative for data-plane admission only
while its exact service owner remains current and the account store is ready.
Calendar sharing and the explicit Emaild profile handoff are implemented. An
Emaild profile carries only bounded non-secret presentation and coordination
metadata; it is off by default and does not prove mailbox content was requested
or mail was sent. Credentials cross only the private peer-authenticated lease
channel, never public D-Bus. Files remains connection metadata and does not
authorize a consumer to retrieve credentials or begin content work.

`BeginGoogle` uses the configured project Desktop client and requests only
OpenID/email identity. The snapshot's `googleAvailable` reports registration
availability, not Google network health. Account rows identify their provider;
`emailVerified` refers only to the provider's email claim. Immutable Google
subject, issuer and client registration bind saved identity; display email is
not an account key. Deliberate checks refresh authorization, retaining the
DPoP-bound refresh credential and key only in Secret Service. Missing or changed
registration returns `Error.ProviderUnavailable`, distinct from storage failure.
The XML specifies the authoritative methods, signals, and error names.

`BeginMicrosoft` uses a configured public native client for personal and
work/school identities in Microsoft's global cloud. `microsoftAvailable` is
registration availability, not network reachability. Only `openid profile email
offline_access` is requested. Account identity includes the verified tenant
issuer, subject and client registration; labels never merge tenants. Microsoft
does not supply Google's verified-email guarantee: `emailVerified` remains
false. Renewal is pinned to the saved tenant; persistent refresh material and
the original nonce/issuer remain in Secret Service, not the public snapshot.
Policy and interaction-required errors use fixed safe codes without raw provider
descriptions. The same caller-scoped cancellation and local-removal rules apply.

`BeginFastmail` requests only the JMAP core scope. `fastmailAvailable` reports
native registration availability. The fixed Fastmail origin, client registration
and sole personal JMAP account ID bind the saved connection; the session username
is only a label, and `emailVerified` remains false. No JMAP content methods run.
Fastmail refresh tokens are single-use, so the registry marks renewal before
sending it and clears that marker only when the verified replacement is securely
committed. Interruption requires reconnect, including after service restart;
`Error.ReconnectRequired` refuses replay before any keyring or provider request.
The version-11 account registry validates and migrates versions 1–10 when loaded;
unsupported future versions fail closed. The renewal marker and credentials are
not public snapshot fields. This registry version is separate from the public
Accounts1 `serviceModelVersion`, which is currently 6.

`BeginCalDav` validates app-password calendar connections for `icloud`, `yahoo`,
`fastmail` and custom `caldav`. Presets constrain the HTTPS credential origin;
custom servers use an explicit HTTPS address. `ConnectCalendars` attaches an
independently retained CalDAV credential to an existing Nextcloud or Fastmail
account; Nextcloud reuses its authorized app password, while Fastmail requires
explicit separate calendar credentials. `CheckCalendars` repeats metadata-only
discovery. These methods do not grant event sharing or directly retrieve events.
An existing explicit sharing grant remains in force: discovery or reconnect can
reconcile its managed EDS sources, and authorized background synchronization can
continue independently.

`caldavAvailable` reports adapter availability, not provider health. Optional
account fields `calendarOnly`, `calendarStatus` and `calendar` expose only the
validated bootstrap, principal, home, bounded calendar URL/name inventory and
last check time. Credential generations remain private. Reconnect pins the
saved principal; labels never prove an identity match. Attached calendar grants
survive independent identity-token renewal, and removal deletes both grants after
managed calendars acknowledge their pause.

`SetCalendarSharing(requestId, accountId, enabled)` is a separate explicit grant.
Sharing is off by default; the client discloses event downloads, same-user EDS
access, unencrypted local event caches and retained offline changes before
enabling it. The persisted request continues after its UI closes; cancellation
does not undo it. The account's `calendarSharing` object reports saved `enabled`,
observed `status` and a safe `errorCode`. `calendarSharingAvailable` reports bridge
availability to attempt setup, not proof that the backend or provider is ready.
Only the actual backend's matching fresh-generation capability acknowledges an
active or paused source. Active admission is not an upload receipt.

The bounded `calendarSources` list contains exact managed source UID, account,
provider, display names, calendar URL, login name, non-secret sync-state token,
retention disposition and observed status/error. Credential generations and
passwords are never included. Calendard validates these descriptors before native
EDS access; it does not enumerate or adopt arbitrary EDS sources by UID prefix.
Retained sources can outlive their account. Removal parks them rather than
deleting downloaded events or unsynchronized changes. A pause timeout is shown as
unconfirmed and prevents credential/account removal from claiming completion.

`RequestCalendarAuthentication(sourceUid)` is a secret-free native EDS wake-up
request. Its boolean means admitted, not authenticated. Accountsd revalidates the
saved account, grant, UID, URI, login and generation and sends transient credentials
directly through native EDS after actual backend capability checks. The EDS module
never prompts for, stores or returns a second password copy. No new credential
broker, event database or synchronization daemon is introduced.

Service-model version 5 adds an experimental iCloud Drive Files projection to
an existing iCloud account. `BeginICloudDriveFiles` accepts the Apple Account
identifier, a primary password that is never returned or broadcast, and an
explicit retention choice; the password is retained only after explicit opt-in
and a successful commit.
`SubmitICloudDriveChallenge` accepts only the initiating caller's six-digit code
or the closed `sms` response when advertised. `ICloudDriveChallenge` is a
caller-targeted signal containing only a closed challenge kind and capability
hint. Neither credentials, provider prose nor protected adapter state may enter
the public snapshot or a broadcast signal.

The connection owns two independent Secret Service items: a passwordless
adapter session and, only after explicit opt-in, a reconnect password. Routine
`CheckFiles` reads only the session item and cannot unlock or deserialize the
reconnect password. `DisconnectFiles` removes both items for this connection
without changing the account's Calendar or Email services. The exact qualified
adapter uses only a verified private per-user tmpfs runtime directory, with no
ordinary `/tmp` or persistent-path fallback. It validates only Drive
service/session initialization; it does not fetch
root metadata, enumerate or transfer files, mount, synchronize, write or index.
`Error.DependentService` refuses replacement of the iCloud identity bound to
Drive and service-scoped removal of a primary iCloud Email identity while Drive
remains attached, even when another service could otherwise become primary.
Primary Calendar reconnect, a primary Email service disconnect, and a primary
Email identifier change therefore require disconnecting Drive first. Removing a
secondary service and a password-only Email reconnect with the same identifier
remain admissible. CalDAV Calendar connections retain the existing API rule that
they cannot be disconnected independently; `RemoveAccount` can still remove the
complete local graph together.
All operation results retain the existing caller-scoped `OperationFinished`
contract.

## Searchd

Search1 exposes Searchd's immutable, generation-numbered installed-application
catalog plus its opt-in filesystem index, authored Settings catalog, fixed Web
providers, typed maintenance, and activation. Application `ready` means the
latest refresh published;
`degraded` means a failed refresh retained an earlier usable generation;
`unavailable` means no complete generation exists. A transient refresh never
hides the retained generation.

Browse and query rows contain bounded display metadata and typed match data
only. Desktop Entry source paths, `Exec` text, argv, working directories, and
native GIO handles never cross the interface. Only safe themed-icon names are
published; file-backed and malformed icons become empty. Application and
declared-action activation accept catalog identities rather than commands.
Declared-action icons are an optional wire field and are empty in the native
GIO catalog: GDesktopAppInfo exposes action IDs and localized names but has no
action-icon accessor, and Searchd does not independently parse action groups.

Favorites are read from HyprShelld's existing configuration authority. They
are never accepted as caller-owned ranking input. Searchd observes the ordered
`LauncherFavoriteDesktopIds` projection and publishes a new catalog generation
when its effective order changes. Invalid or unavailable configuration authority
clears the live Favorites projection without altering persisted configuration.

Filesystem querying is disabled until Config1 publishes an enabled policy with
at least one selected root. Each committed SQLite generation is bound to the
exact configuration revision and complete policy digest. Search results expose
bounded display metadata, closed match provenance, and opaque
caller/request/generation-bound IDs; they never expose an actionable path.
Extracted content and document metadata remain private generation data. A
control-free, 240-code-unit excerpt may cross Search1 only when matched excerpts
are enabled and an extracted field matched. Open and Show in folder resolve
those capabilities and revalidate the current root policy. Lifecycle and
maintenance methods report only bounded counts and closed status/error fields.
Deleting the stored index removes only Searchd's private database members, not
source files.

Settings results are capabilities over a build-checked authored route catalog.
No route, anchor, QML filename, object path, URL, command, or argv crosses the
result interface. Activation revalidates the exact catalog destination before
starting the fixed Settings executable.

Web state contains one closed engine ID from the built-in manifest. Search1
accepts no arbitrary endpoint or URL template. `ActivateWebSearch` validates
the current enabled engine and encodes the bounded query only after explicit
activation; ordinary querying and result composition perform no network or
browser action.

## Coordinator

`FailedUnits` contains sorted, unique HyprShelld systemd user-unit names whose
persistent failure requires action. `Healthy` is true exactly when that list is
empty. Successful `RestartComponent` means the bounded recovery request was
accepted; health changes only after systemd reports recovery.

`ComponentStates` maps each managed unit name to its systemd state.
`ControlComponent` accepts `start`, `stop`, or `restart` for
`hyprshelld-audiod.service`, `hyprshelld-bard.service`,
`hyprshelld-dockd.service`, `hyprshelld-trayd.service`,
`hyprshelld-launcherd.service`, `hyprshelld-surfaced.service`,
`hyprshelld-configd.service`, `hyprshelld-componentd.service`,
`hyprshelld-compositord.service`, `hyprshelld-searchd.service`, and
`hyprshelld-colord.service`. Success means systemd accepted the job.
Watch `ComponentStates` for the result. `RestartComponent` remains
available for persistent failures.
Dock start and restart require an enabled `Config1.DockEnabled` preference. A disabled dock returns
`org.hyprshelld.Coordinator1.Error.ComponentDisabled`. Stopping the dock leaves the saved preference intact.
Starting or restarting the tray without an active renderer returns the same error.

Restart errors have these meanings:

- `org.hyprshelld.Coordinator1.Error.UnknownComponent`: the supplied unit name
  is not in the coordinator's allowlist;
- `org.hyprshelld.Coordinator1.Error.ComponentNotFailed`: the unit is known but
  has no persistent failure eligible for a manual restart; and
- `org.hyprshelld.Coordinator1.Error.RestartFailed`: systemd did not accept the
  bounded restart request.

## Configuration

`IdleLockSettingsJson` is a closed version-1 tuple containing `enabled`
(default false), integer `timeoutMinutes` (1 through 1440, default 5), and
`lockBeforeSleep` (default true). `SetIdleLockSettings(json, expectedRevision)`
and `ResetIdleLockSettings(expectedRevision)` use the existing configuration
revision, persist a real change before one combined property/revision
notification, and return the resulting revision. An unchanged tuple does not
write or increment it. Invalid shapes or values return
`org.hyprshelld.Config1.Error.InvalidIdleLock`; existing revision and persistence
errors retain the saved tuple. Disabling the tuple retains the timeout and
sleep choice but disables both inactivity and before-sleep coordination.
Neither setter directly locks, unlocks, sleeps, starts the shell, or changes a
competing idle manager.

IdleLock1 is served by the existing coordinator, not a separate daemon. Its
read-only `SnapshotJson` and `SnapshotChanged` signal contain a version-1
`{version, status, message}` object. Status is one of `off`, `shell-stopped`,
`starting`, `running`, `external-owner`, `failed`, or `unavailable`. It describes
the fixed `hyprshelld-hypridle.service` runtime, not a session-lock acquisition
or sleep-inhibitor receipt. `Retry()` requests another reconciliation of the
saved preferences; it accepts no settings or service name, and its empty reply
does not confirm that automatic locking has started. Settings reads and retries
without D-Bus activation, so inspecting this state cannot start the shell.

`DockEnabled` stores whether the optional dock should run in the shell
session. It defaults to false. `SetDockEnabled` and `ResetDockEnabled` return
the configuration revision. Reset restores false. An unchanged choice keeps
its revision and sends no change signal. The running coordinator observes
this preference and owns service lifecycle.

`DockIconSize` is the requested dock icon size in logical pixels. It defaults to
42. `SetDockIconSize(size)` accepts whole numbers from 24 through 96.
`ResetDockIconSize()` restores 42. Both return the saved revision. Changes
publish the size and revision together and can be saved while the dock is off.
A client connected to an older Config1 owner can use the default size and
disable editing when the property is absent.

`DockItemSpacing` is the space between consecutive dock items in logical pixels.
`SetDockItemSpacing(spacing)` accepts whole numbers from 0 through 32.
`ResetDockItemSpacing()` restores the default of 8. Both methods return the
saved revision. A change publishes the spacing and revision together, including
when the dock is off. Reapplying a saved value keeps the revision. Older
authorities omit the property. Clients can use the default and disable editing.

`DockPins` contains the ordered desktop file IDs beside the fixed Settings
launcher. `MaximumDockPins` advertises the limit of 64 distinct applications.
`AddDockPin(desktopId)` appends an app.
`RemoveDockPin(desktopId)` removes that app and preserves the order of the
others. Repeating either operation keeps the revision. `ReplaceDockPin(oldId,
newId)` changes an existing pin in place and rejects stale or duplicate IDs.
`MoveDockPinBefore(desktopId, beforeId)` puts the first named app directly
before the second. They must be adjacent at the time of the request. A repeat
with both already in that order keeps the revision. An invalid pair leaves
the order intact.
These operations persist atomically and return the resulting revision. Search1
checks the catalog when launching, so an uninstalled app can still be unpinned.
Dock visibility and Launcher favorites have their own settings.

`DockPinDropSupported` advertises `MoveDockPinTo(desktopId, targetId, expectedPins)`.
Pass the complete ordered `DockPins` list captured at drag start. Config1 moves
the source app to the target's original index in one durable revision. Moving
to the same position leaves the revision unchanged. If the list differs at
drop time or either app is absent, Config1 rejects the request and preserves
the current order. An unrelated preference change does not invalidate a drop.

For earlier clients, `DockPinnedDesktopIds` exposes the first two pins and
`DockPinnedDesktopId` exposes the first pin or an empty string. `SetDockPinnedDesktopId(desktopId)` replaces the first pin, or adds it
if the dock has no app pins. An empty string removes the first pin. A remaining
pin becomes the first. Config1 publishes the complete list and revision on
each change, together with each earlier property whose value changed. A
client connected to an earlier Config1 with only the two-pin property can
still add or remove up to two pins. Reordering requires `MaximumDockPins`
and `DockPins`.

Snapshot version 44 adds `MapProvider`. Older snapshots default to `ask`.
`SetMapProvider(provider, expectedRevision)` accepts `ask`, `apple` or `google`.
`ResetMapProvider(expectedRevision)` restores `ask`. Both reject stale revisions
and return the saved revision. Only the preference is stored. The caller
handles the destination locally and opens it on explicit user action.

Snapshot version 43 adds two Night Light preferences. Existing profiles keep
their schedule, with `NightLightBrightness` set to 100 and `NightLightTwilight`
set to false. Config1 publishes both with the complete Night Light settings
and `Revision` after a saved change.

- `SetNightLightDimming(brightness)` sets the overnight software brightness
  target from 50 to 100 percent. The display dims over the first two hours
  of the night and recovers during the last hour. A target of 100 disables
  dimming. Hardware brightness stays independent.
- `SetNightLightTwilight(twilight)` blends the day and night temperatures
  for 30 minutes on either side of each solar or fixed time boundary. When
  disabled, the existing `NightLightGradual` solar preference applies.
- `SetNightLightEnabled(enabled)` toggles the filter. An automatic schedule
  can still drive the theme while the filter is off.
- `SetNightLightTemperature(temperature)` sets the night temperature in
  kelvin (2500–6000) and raises the day value to match if it was lower.
- `ApplySunsetRoutine()` enables automatic Night Light, twilight blending,
  4000 K at night, 6500 K by day and 80 percent night brightness. It also
  sets automatic appearance to follow Night Light in the same revision.
  The schedule and location source stay unchanged.

`SetNightLightSettings` preserves both new preferences.
`ResetNightLightSettings()` resets them along with the other Night Light
preferences. Clients can detect routine support by checking for both new
preferences and both runtime properties below in `GetAll`.

`NightLightCurrentBrightness` reports the applied software percentage, with
0 for unknown. `NightLightOverride` reports `auto`, `warm` or `pause`.
`SetNightLightOverride(mode)` returns the current revision without saving
anything. An enabled automatic schedule with a future transition is required
for `warm` (apply night targets) or `pause` (neutral display). Either ends
at the next transition, or earlier on a schedule change, disable, restart or
return to `auto`. Overrides leave the theme schedule unchanged. Runtime
properties can change independently of `Revision`.

Snapshot version 42 adds `PreferredBluetoothAdapter`. An empty string selects
Automatic and is the default for new and upgraded profiles. An explicit
selection stores the local controller's uppercase colon-separated address.
`SetPreferredBluetoothAdapter(address)` changes the preference and returns
the saved revision. Clients observe the address and revision together. Radio
power is read from and written to the selected BlueZ `org.bluez.Adapter1`.

Snapshot version 41 adds the boolean `BatteryWarningsEnabled`. It defaults to
true for new and upgraded configurations. `SetBatteryWarningsEnabled(bool)`
updates the preference and `ResetBatteryWarningsEnabled()` restores the default.

Snapshot version 40 adds the shared `tray` preferences. Earlier snapshots use
the defaults. A tray change publishes all seven properties below with
`Revision` after persistence. Each method returns the saved revision, and
repeating the current values leaves it unchanged.

- `SetTrayAppearance(limit, spacing, expansion, tint, strength)` updates
  `TrayVisibleLimit` (0 for automatic or 1–20), `TrayIconSpacing` (0–20 logical
  pixels), `TrayExpansion` (`popup` or `inline`), `TrayTint` (`none`, `monochrome`,
  `primary` or `secondary`) and `TrayTintStrength` (0–100 percent). The defaults
  are 0, 8, `popup`, `none` and 70, respectively.
- `SetTrayOrganization(order, hidden, expectedOrder, expectedHidden)` replaces
  `TrayOrder` and `TrayHidden` together if both expected lists still match.
  Capture them before starting a drag or edit. On `TrayOrganizationChanged`,
  reload both lists before retrying. Appearance changes do not invalidate a
  pending organization edit.
- `ResetTrayPreferences()` restores the appearance defaults and clears both
  lists. It leaves widget placement and enablement unchanged.

Each list holds up to 256 unique, case-sensitive StatusNotifierItem IDs. An
ID must contain 1–256 UTF-16 units, with no surrounding whitespace, control
or format characters, or line or paragraph separators. A hidden ID may also
have an ordering preference. Keep per-registration tokens, item titles and
tooltips out of these lists. Invalid requests return `InvalidTrayAppearance`
or `InvalidTrayOrganization` in the Config1 error namespace.

`ConnectedFrameEnabled` enables the frame on the displays selected by
`ConnectedFrameOutput`. `SetConnectedFrameEnabled` and
`ResetConnectedFrameEnabled` persist the choice and return the resulting
revision. The default and Reset value is false. Switching the layout preserves
the frame display, standalone bar and dock assignments, and dock enablement.

`FrameRailThickness` is an unsigned integer from 2 to 100 logical pixels.
`SetFrameRailThickness` persists the width and `ResetFrameRailThickness`
restores 16. Both return the resulting revision and preserve the saved layout
and dock choices. An out-of-range write returns `InvalidFrameRailThickness`.
A write of the current value keeps the revision and emits no change signal.

`FrameInnerRadius` sets the inner corner radius in logical pixels from 0
(square corners) through 100. `SetFrameInnerRadius` persists the preference.
`ResetFrameInnerRadius` restores 23. Both return the resulting revision.
Writing the current radius preserves the revision and emits no change signal.
Out-of-range writes return `InvalidFrameInnerRadius`. This preference changes
only the frame contour and preserves the rail thickness and window work area.

`BarAttachmentMode` accepts `automatic` and `always-attached`.
`SetBarAttachmentMode` persists a change and `ResetBarAttachmentMode` restores
`automatic`. The bar applies the mode independently of managed Hyprland gaps.

`StandaloneBarOutput` selects where to show the bar on displays using the
standalone layout. The default empty string selects all such displays. A
connector name selects one display and remains saved during a disconnect.
`SetStandaloneBarOutput(output)` returns the resulting revision. Each
display using the connected frame includes its own bar.

`StandaloneDockOutput` selects where the enabled dock appears on displays
using the standalone layout. The default empty string selects all such
displays. A connector name selects one display and may be saved while it is
disconnected. `SetStandaloneDockOutput(output)` returns the resulting
revision. Each display using the connected frame includes the dock when
`DockEnabled` is true.

The four panel edge properties accept `top`, `bottom`, `left` and `right`.
`StandaloneBarEdge` and `ConnectedFrameBarEdge` default to `top`.
`StandaloneDockEdge` and `ConnectedFrameDockEdge` default to `bottom`.
Each `Set…Edge(edge)` method returns the committed revision (including a
no-op). A bar and an enabled dock may share an edge on different monitors.
Placement, enablement, display assignment and frame changes that would claim
the same edge on a shared monitor return `EdgeOccupied` and preserve the
previous configuration and revision. A frame's bare rails permit placement.
Configured outputs include disconnected connectors and monitors attached later.

`StandaloneBarVisibilityMode` accepts `always` (default), `auto-hide` or
`dodge` (hide on overlap). `SetStandaloneBarVisibilityMode(mode)` returns
the committed revision. The bar evaluates overlap independently on each
standalone display. Connected-frame bars keep their frame behavior.

The original `StandaloneBarAutoHide` property reads true for either hiding
mode. `SetStandaloneBarAutoHide(true)` selects `auto-hide` and false selects
`always`. A mode change publishes its new value, revision and any change to
the boolean in one property notification. Clients using a boolean-only
service can still read and edit its original two choices.

`DockVisibilityMode` accepts `always` (default), `auto-hide` or `dodge`
(hide when a window overlaps). `SetDockVisibilityMode(mode)` stores the choice
for both layouts. A hidden enabled dock retains its assigned edge.

`ConnectedFrameOutput` selects which displays use the frame when
`ConnectedFrameEnabled` is true. The default empty string selects all displays.
A connector name selects one display, including one that is disconnected.
Other displays use their saved standalone bar and dock assignments.
`SetConnectedFrameOutput(output)` returns the resulting revision. Pass an
empty string to restore all displays.

`BarHeight` is measured in logical pixels, defaults to 40, and accepts values
from 24 through 96. `SetBarHeight` and `ResetBarHeight` persist a real change
atomically before publishing it and return the resulting revision. An
idempotent request returns the existing revision without writing or emitting a
change.

The shared shell-border tuple contains `ShellBorderEnabled`,
`ShellBorderWidth`, `ShellBorderRadius`, and
`SyncHyprlandWindowBorders`. Width and radius are measured in logical pixels
and each accepts values from 0 through 20. New state defaults to an enabled
1-pixel border, radius 15, with Hyprland window-border synchronization enabled.
`SetSharedBorder` changes the complete tuple atomically, while
`ResetSharedBorder` restores those defaults. A real tuple change is persisted
before one combined property notification and revision increment; an
idempotent request performs neither.

The shared spacing tuple contains `ShellInnerSpacing`, `ShellOuterSpacing`, and
`SyncHyprlandWindowSpacing`. Inner and outer spacing are logical pixels from 0
through 32. New and reset state uses inner 8, outer 12, and synchronization
enabled. `SetSharedSpacing` changes the complete tuple atomically and
`ResetSharedSpacing` restores those defaults, with the same persistence,
revision, and combined-notification semantics as the border tuple.

`AppearanceMode` is exactly one of `automatic`, `light`, or `dark`.
`automatic` follows the current desktop color scheme; the explicit modes do
not. `SetAppearanceMode` persists a real change before publishing it, while
`ResetAppearanceMode` restores `dark`.

`ControlStyle` is a per-user preference independent of `AppearanceMode`.
`SetControlStyle(style)` accepts exactly `simple`, `fluid`, `structured` or
`precise`. `ResetControlStyle()` selects `simple`. Both methods return the
configuration revision. A real change persists before `ControlStyle` and
`Revision` are published together. Repeating the current choice is a no-op.
Snapshot version 39 adds `controlStyle`. Older snapshots use `simple`.
Clients keep their last validated value during an outage and disable editing
when the connected service lacks this property.

Shared presentation preferences also expose `FontFamily`, `IconTheme`, and
`LockLoginSettingsJson`. Typography and layout setters/resets use an expected
configuration revision. Layout JSON publishes a closed version-2 shape with
clock, avatar, authentication and system-controls positions (nine anchors and
bounded integer offsets), background dimming and blur. Version-1 layout input
remains readable: existing positions are preserved and a bottom-center controls
group is added. Both structural and reference-screen geometry
validation happen before persistence. These methods do not lock or select/start
a display manager. If the caller's account has separately enrolled automatic
login publication, the existing configd publisher can share a coherent saved
appearance afterward; the configuration setter's reply is not a publication receipt.

Optional machine login uses the system-bus `org.hyprshelld.Login1` interface at
`/org/hyprshelld/Login1`. Its closed methods are Inspect, Enroll, Revoke, Publish,
Enable and Restore. Enrollment uses the unique bus caller's UID; administrator
actions use separate Polkit permissions and expected machine-state revisions.
Publish accepts only the bounded public manifest and PNG byte arrays. Global
SnapshotJson/Changed omit caller-relative enrollment; clients must use Inspect
for `callerEnrolled`. Busy, denied, stale and unavailable requests must not be
retried as administrator mutations without a new deliberate request.

Existing configd also exports `org.hyprshelld.LoginPublication1` at
`/org/hyprshelld/Config1/Login`: GetSnapshot, PublishNow and SnapshotChanged.
Its status is disabled, preparing, publishing, published, pending or error.
PublishNow requests saved-state publication; its void reply is not proof that a
new public generation was committed. It does not enroll an account or start a
display manager. Both public interface XML files are included in this directory.

`TimeShowSeconds` is the shared seconds preference, changed with
`SetTimeShowSeconds(bool)`. Resetting Time preferences resets seconds as well.
The former built-in Time component seconds value is promoted once when loading
older persisted preferences; current configurations no longer read component
state for time formatting.

The shared time-format tuple contains `TimeHourCycle` (`12h` or `24h`),
`TimeLocale`, `TimeLeadingZero` (boolean, default false), and `TimeShowPeriod`
(boolean, default true). The two booleans control 12-hour formatting; 24-hour
displays always pad hours and omit the period while retaining both choices.
An empty locale follows the system regional time locale; a
nonempty value must be an exact supported Qt locale identifier, using its
canonical BCP 47 or Qt underscore spelling. Unknown locale names are rejected
instead of using Qt's fallback. `SetTimePreferences(hourCycle, localeName,
leadingZero, showPeriod)` saves all four values atomically
and publishes them together with the resulting revision. An unchanged tuple
performs no write or notification. `ResetTimePreferences` clears the formatting
locale override and derives the hour cycle from the current system regional
time locale and restores the boolean defaults. Neither method changes the
operating-system clock, time zone, synchronization, locale or saved schedules.

Hour format sharing is a separate per-user opt-in. Snapshot format 38 stores
`timeFormatSharing` as a boolean. It defaults to false for new and upgraded
profiles. `SetTimeFormatSharing(bool)` saves the choice and returns the
revision. Enabling requires a writable `org.gnome.desktop.interface`
`clock-format` key. Disabling remains available if support disappears and
discards queued changes without restoring a previous external value.

After a successful opt-in, configd publishes the saved `12h` or `24h` value.
While enabled, a successful preference change or reset publishes only if
the hour cycle changed. Reset preserves the opt-in. Startup, status reads
and external changes never trigger a write. `RetryTimeFormatSharing()`
explicitly republishes the saved choice without advancing the revision.

`GetTimeFormatSharingStatus()` returns an `a{sv}` containing `enabled` (b)
and `status` (s). Read it again on `TimeFormatSharingStatusChanged()`.
`unavailable` and `read-only` describe support regardless of the saved
opt-in. Otherwise the status is `off`, `sharing`, `shared` (confirmed match),
`different` (mismatch) or `failed` (the requested update was not confirmed).
The returned revision confirms only the local save. An external failure
leaves the saved choice intact.

ConfigClient exposes `timeHourCycle`, `timeLocale`, `timeLeadingZero`,
`timeShowPeriod`, `timePreferencesSupported`,
and `timePreferencesChanged`, with the asynchronous `setTimePreferences` and
`resetTimePreferences` methods. Its existing busy and error properties describe
save progress and failures (`lastErrorOperation` is `time-preferences`). Older
services that omit all four properties remain usable for other settings, but Time
controls are unavailable; incomplete or invalid tuples are rejected.

`LauncherFavoriteDesktopIds` is the persisted, ordered list used to project the
Launcher's Favorites category. `SetLauncherFavoriteDesktopIds` accepts at most
64 unique desktop IDs. Each ID must contain 1 through 512 well-formed UTF-16
code units and no control characters. An ID need not exist in the current
application catalog: missing applications remain in their original position so
they can return after installation or catalog recovery.
`ResetLauncherFavoriteDesktopIds` restores the empty list.

The Search experience tuple defaults to `full-launcher`, application and Web
results enabled, and the `duckduckgo` engine. The filesystem tuple defaults to
disabled with no roots and conservative traversal. `SetSearchFilesystem`
changes only that baseline traversal tuple and preserves the advanced indexing
tuple. `SetSearchFilesystemIndexing` atomically controls text/markup content,
source-code content, document content, document properties, curated
photo/music/video descriptive metadata, embedded GPS/location, bounded textual
`user.*` extended attributes, the closed 1/5/10/25-MiB extraction limit
(default 5 MiB), and matched excerpts. Embedded location is valid only while
media metadata is enabled. Matched excerpts are valid only when at least one
extracted source is enabled.
`ResetSearchFilesystem` restores both baseline and advanced defaults.

The current snapshot format is version 44. Valid version-1 through version-43
snapshots migrate during loading without incrementing their revision. Version 1
receives the established border migration; later versions retain their complete
border tuple. Versions 1 and 2 receive inner 8, outer 12, and spacing
synchronization disabled so an upgrade does not replace existing managed gaps;
version 3 and later retain their complete spacing tuple. Versions 1 through 3
receive `dark`, which preserves the presentation used before appearance modes
existed. Versions 1 through 4 receive the default appearance-automation and
Night Light state. Versions 1 through 5 receive an empty Launcher favorites
list. Versions 1 through 6 receive default Search experience and filesystem
state. Version 7 retains its baseline Search state and receives the default-off
document-indexing tuple. Version 8 retains that tuple and receives the three
default-off media, embedded-location, and textual-user-xattr options. The
recovery snapshot is rewritten before the active snapshot and before
publication.

Versions 1 through 15 receive `12h` and an empty formatting-locale override,
preserving the earlier Time presentation. New and defaulted state derives its
initial hour cycle from the system regional time locale. The upgrade retains
all existing wallpaper, colors, schedules, settings, and exact revision values.

Version 17 introduced shared typography, the lock/login layout, and shared
seconds. Older snapshots receive those defaults, with the former built-in Time
component's seconds choice promoted once where present. Upgrading version 17
retains its saved seconds and never rereads that retired component preference.
Versions through 17 receive the default-off automatic-locking tuple in version
18. Existing version-1 layout positions remain unchanged when adding the
controls group; the native presentation can compact a layout that no longer
fits, while subsequent layout saves must pass current geometry validation.

Version 19 adds `barAttachmentMode`. Earlier profiles migrate to `automatic`
with their existing revision, shared spacing and compositor synchronization choices.
Version 20 adds the boolean `dockEnabled`. Earlier profiles start with the
dock off and retain their other stored preferences.
Version 21 adds the boolean `connectedFrameEnabled`. Earlier profiles start
with the frame off and keep the saved dock and bar placement choices.
Version 22 adds the integer `frameRailThickness`. Earlier profiles retain
the original 16-pixel rails, their saved layout and their revision.
Version 23 adds the integer `frameInnerRadius`. Earlier profiles load with
a 23-pixel radius and retain their rail thickness and exact revision.
Version 24 adds `notificationHistoryEnabled`, defaulting to false on upgrades
and first run. `SetNotificationHistoryEnabled(bool)` changes this preference.
`ResetNotificationHistoryEnabled()` restores false. Config1 publishes the
boolean and revision together through `PropertiesChanged`. The preference
stores no notification content.
Version 25 adds `hideLockScreenNotifications`. New and migrated profiles
default to true. `SetHideLockScreenNotifications(bool)` changes the preference
independently of the lock layout and session history. Its reset restores true.
Clients require an explicit false from the current Config1 owner before
presenting notification information on Hyprlock.
Version 26 adds `standaloneBarOutput`. New and migrated profiles select
all displays by default.
Version 27 adds `dockPinnedDesktopId`, an empty string on new and upgraded
profiles until a user pins an application.
Version 28 stores the ordered list in `dockPinnedDesktopIds`. Migration moves
a saved pin into the first position. A profile without a pin starts with an
empty list.
Version 29 adds `dockIconSize`. Earlier snapshots receive the 42-pixel default
and retain their saved pin order and revision.
Version 30 adds `dockItemSpacing`. Earlier profiles receive 8 logical pixels
and retain the icon size, pin order and revision.
Version 31 adds `standaloneDockOutput`. Earlier profiles start with all dock
displays selected and retain their bar display and other settings.
Version 32 adds `connectedFrameOutput`. Earlier profiles retain the frame on
all displays and preserve both standalone display selections.

Version 33 adds `standaloneDockEdge`. Earlier profiles retain the bottom dock,
all three display assignments, geometry and pin order.
Version 34 retains that dock edge and adds the standalone bar edge, both connected-frame edges and the dock visibility mode. Migrated profiles keep the top bar, bottom framed dock and always-visible behavior.

The active snapshot follows the XDG base directories at
`$XDG_CONFIG_HOME/hyprshelld/settings.json`, normally
`~/.config/hyprshelld/settings.json`. Its last-known-good recovery snapshot is
internal state at `$XDG_STATE_HOME/hyprshelld/settings.last-good.json`, normally
`~/.local/state/hyprshelld/settings.last-good.json`.

`RecoveryState` describes startup loading for the current service lifetime:

- `normal`: valid state loaded, or no state existed on an ordinary first run;
- `recovered`: damaged active state was replaced by last-known-good state; or
- `defaulted`: damaged active state existed and no valid last-known-good state
  was available, so defaults were used.

Clients treat unknown future values as non-normal and display a recovery
warning.

Configuration errors have these meanings:

- `org.hyprshelld.Config1.Error.DockPinLimitReached` indicates that adding another app would exceed `MaximumDockPins`.
- `org.hyprshelld.Config1.Error.DockPinOrderChanged` indicates a stale or unavailable target for a dock move. `MoveDockPinBefore` requires two distinct adjacent pins. `MoveDockPinTo` requires both pins and an exact match for the captured list.
- `org.hyprshelld.Config1.Error.DockPinNotFound` indicates that the app selected for replacement has since been unpinned.
- `org.hyprshelld.Config1.Error.DockPinAlreadyPinned` indicates that the replacement app occupies another position.
- `org.hyprshelld.Config1.Error.InvalidDockPinnedDesktopId` indicates an invalid desktop ID or the built-in Settings entry.
- `org.hyprshelld.Config1.Error.InvalidStandaloneBarOutput` indicates an invalid connector name.
- `org.hyprshelld.Config1.Error.InvalidStandaloneDockEdge` and `InvalidPanelEdge` indicate an unknown edge.
- `org.hyprshelld.Config1.Error.EdgeOccupied` identifies a bar or dock already claiming the requested edge.
- `org.hyprshelld.Config1.Error.InvalidStandaloneBarVisibilityMode` indicates an unknown standalone bar visibility mode.
- `org.hyprshelld.Config1.Error.InvalidDockVisibilityMode` indicates an unknown visibility mode.
- `org.hyprshelld.Config1.Error.InvalidStandaloneDockOutput` indicates an invalid dock connector name.
- `org.hyprshelld.Config1.Error.InvalidConnectedFrameOutput` indicates an invalid frame connector name.
- `org.hyprshelld.Config1.Error.InvalidBarAttachmentMode`: an unknown placement mode.
- `org.hyprshelld.Config1.Error.InvalidBarHeight`: the requested height is
  outside the accepted range;
- `org.hyprshelld.Config1.Error.InvalidSharedBorder`: the requested border
  width or radius is outside the accepted range;
- `org.hyprshelld.Config1.Error.InvalidSharedSpacing`: the requested inner or
  outer spacing is outside the accepted range;
- `org.hyprshelld.Config1.Error.InvalidAppearanceMode`: the requested mode is
  not `automatic`, `light`, or `dark`;
- `org.hyprshelld.Config1.Error.InvalidControlStyle` indicates an unknown control style.
- `org.hyprshelld.Config1.Error.InvalidTimePreferences`: the hour cycle or
  regional formatting locale is unsupported;
- `org.hyprshelld.Config1.Error.TimeFormatSharingUnavailable`: enabling or
  retrying requires a writable app setting, and retrying requires opt-in;
- `org.hyprshelld.Config1.Error.InvalidLauncherFavorites`: the ordered desktop
  ID list violates its count, uniqueness, text-length, well-formed UTF-16, or
  control-character constraint;
- `org.hyprshelld.Config1.Error.InvalidSearchExperience`: the requested Search
  surface, result-source, or Web-engine tuple is outside its closed bounds;
- `org.hyprshelld.Config1.Error.InvalidSearchFilesystem`: the requested roots,
  traversal policy, extracted-source tuple, input-size enum, or excerpt
  dependency is invalid; and
- `org.hyprshelld.Config1.Error.PersistenceFailed`: the new state could not be
  persisted atomically, so the active value and revision remain unchanged.

## Compositor configuration

### Recovering a missing configuration in Compositor1

The current service registers `/org/hyprshelld/Compositor1`. If the last
applied generation and its ownership record are absent, the service checks
the saved state before offering recovery. An unsafe tree or an outstanding
transaction cannot be resolved this way.

When `LoadState` is `missing-generation`, `Available` is true and `Writable`
is false. The saved revision can be read, but no applied generation is
claimed. Obtain explicit confirmation for that revision before calling
`ResolveMissingConfiguration(expectedRevision, restoreLastGood)`. A true
flag copies the last applied settings. False selects the factory settings.

The service preserves all three previous records before committing a
decision. Recovery advances the desired revision once and returns that
revision. Re-read the snapshot after a lost reply or a revision conflict.
The entrypoint remains unmanaged. Adoption still requires a separate
confirmation and the normal path and session checks.

### Compositor2 contract

The following describes the versioned contract for Compositor2. Its
compatibility rules apply only when that interface is active.

Compositor2 is the authority-epoch contract for the sole desired-state and
generated-Lua authority. It is served by the existing
`org.hyprshelld.Compositor1` destination at `/org/hyprshelld/Compositor2`
with interface `org.hyprshelld.Compositor2`. This is one activation name, one
compositord process, one store lease, and one writer; the numeric interface
version does not introduce another daemon.

The `AuthorityId` is a random durable 128-bit authority epoch encoded as
exactly 32 lowercase hexadecimal characters. `GetSnapshot` returns it with
the canonical desired bytes, revision, and both catalog digests. Every ordinary
mutation and explicit shared-visual retry accepts
`expectedAuthorityId` and `expectedRevision`; each display terminal action
accepts `expectedAuthorityId` and `expectedPreviewRevision`. After
availability and writability, the authority ID is compared before catalog
digests and revision.
The candidate passed to `ReplaceSnapshot` must embed the exact expected
authority ID and revision. A revision, digest, retry, draft, or private display
token from another authority is never accepted even when its numeric values
happen to match.

The legacy `/org/hyprshelld/Compositor1` object is a compatibility sentinel.
From the first public instant its `Available` and `Writable` properties
remain permanently false, so no legacy desired-state property tuple is
authoritative. Its exact readable-method allowlist is
`GetConnectedDisplays` and `GetConnectedInputDevices`. Every other method,
including all desired-state reads, catalog reads, confirmation-capability
reads, and every mutation, permanently returns
`org.hyprshelld.Compositor1.Error.UpgradeRequired`. New clients use
Compositor2 and must not fall back to Compositor1 after `UpgradeRequired`.

The Compositor2 XML and tests are dormant contract material in this source
slice: no runtime adaptor or registered Compositor2 object is inferred by their
presence. The reviewed Restart methods are part of that dormant ABI, but no
public phase-advance, Cancel, or RestartUnit method exists and `restart` remains
an unavailable activation requirement in the selected runtime.

The compositor bus name is acquired before compositord opens the persistent
store, takes its exclusive lease, or performs recovery. Until reconciliation
finishes, `Available` and `Writable` are false and ordinary authority
methods fail `Unavailable`. Losing the D-Bus name race therefore cannot
repair or mutate another instance's store.
`Writable` describes only whether that desired-state authority accepts
mutations; it does not imply that the installed activation executor can satisfy
the activation reported by `RequiredActivation`.

`GetSnapshot` returns one complete canonical Hyprland desired-state document,
its authority ID, revision, and the exact scalar and action catalog digests
that own those bytes. `GetOptionCatalog` returns five values in this exact
order: `optionCatalog`, `authorityId`, `revision`, `catalogDigest`, and
`actionCatalogDigest`. The catalog reply is bounded to 4 MiB and fails
`Unavailable` unless its SHA-256 equals the returned `catalogDigest`.

`GetActionCatalog` returns seven values in this exact order: `actionCatalog`,
`configSchema`, `authorityId`, `revision`, `catalogDigest`,
`actionCatalogDigest`, and `configSchemaDigest`. The canonical action catalog
is bounded to 1 MiB and the schema to 2 MiB. The schema digest is the SHA-256
of those exact schema bytes. The combined action digest is the SHA-256 authority
over the canonical action-catalog JSON, one newline, and those exact schema
bytes; it must equal the returned `actionCatalogDigest`.
Compositord serves both catalog methods from the already parsed, retained
authority and never reopens a catalog or schema path to answer either request.
Each getter returns one coherent retained in-memory authority tuple; clients
reject any mismatch with `GetSnapshot` or the coherent properties and reacquire
all authority material. These are read-only authority views: they do not change
desired state, the persistent store, generated files, the managed entrypoint,
or live Hyprland configuration. `ReplaceSnapshot` compares the authority ID, both catalog
digests, and revision before parsing the candidate. The candidate embeds the
current expected authority ID and revision; a real change is assigned exactly
the next revision within the same authority and is made durable before one
coherent property tuple is published. If that successful response is lost, an
exact retry using the immediately preceding tuple returns the already-committed
revision only inside that authority, without incrementing twice. Replacement
only changes desired state. It never generates Lua, changes the compositor
entrypoint, or reloads Hyprland.
Managed cross-field safety is checked only for a real changed candidate, after
the exact no-op and immediately preceding lost-reply cases. In particular,
inner glow may be enabled only when its effective range is at least 10. A
disabled range from 0 through 9 remains an exact writable compatibility value;
an enabled low-range candidate returns `InvalidSnapshot` without a revision or
write. Existing structurally valid low-range state remains readable so it can
be repaired by disabling glow or raising the range.
Before persistence, it resolves shared-visual authority from the current
verified Config1 projection, then the retained last verified projection, then
the current desired resolved values. It preserves synchronized border and
spacing values unless the resolved group policy explicitly permits an override,
and always preserves the exact unique final protected maximized-window rule.
Failure returns `ControlledByHyprShelld` before desired state is replaced.

The durable desired snapshot and recovery transaction records live below
`$XDG_STATE_HOME/hyprshelld/compositor`; they are service authority, not Lua
source. The generated tree and the user-owned customization file remain in the
Hyprland configuration root.

`ManagementState` is `unmanaged`, `managed`, `preview`, or `conflict`.
`preview` is reserved for a receipt-bound transient display target; the other
states are derived from the exact committed ownership record and entrypoint
digest, never from a comment in a Lua file. The stable entrypoint is
`$XDG_CONFIG_HOME/hypr/hyprland.lua`; generated immutable trees live below
`$XDG_CONFIG_HOME/hypr/hyprshelld`. Compositord watches the config root and its
parent for entrypoint creation, deletion, replacement, and path invalidation,
and it independently re-probes before every live activation, adoption, or
recovery operation. A `managed` observation therefore requires the ownership
record, current regular-file digest, verified generation, and authority
`GenerationDigest` to agree; any mismatch is `conflict`. Startup never claims
an existing entrypoint.
`AdoptManagedConfiguration` is the only ownership transition. The caller must
bind the exact bytes of an existing regular file, or assert actual absence with
an empty digest. Unsafe, unreadable, non-regular, or concurrently changed paths
fail closed. Before staging, adoption requires a currently verified, available
Config1 shared-visual authority. It returns `ControlledByHyprShelld` when that
authority is unavailable or unverified, even when the last verified border or
spacing policy was an override. A current group synchronization override
permits divergent desired values for that group. Synchronized-value divergence
or a missing or altered exact protected maximized-window rule also returns
`ControlledByHyprShelld`. It returns before any generation is prepared or
entrypoint is adopted. Adoption also verifies managed cross-field safety
immediately before staging; an unsafe desired target returns
`VerificationFailed` before a generation or entrypoint change. Before changing the
stable path, compositord durably preserves a
recoverable original, writes a live-activation journal that binds the prior and
target entrypoints, and stages and verifies the entire managed generation. It
then publishes a regular managed entrypoint with an atomic no-replace or
exchange operation and synchronizes the config directory. Ownership is not
finalized until live proof and the authority commit both succeed.
`user-custom.lua` remains outside generated generations and is created only
when absent.

The public `org.hyprshelld.Compositor1` D-Bus name is the production singleton:
only after acquiring it does the authority take its store lease and duplicate
retained descriptors for the state, config, managed, and generation roots into
the publisher. Publisher operations remain descriptor-relative and revalidate
that every canonical path still names the retained inode before and after each
transition phase. If a canonical tree is renamed and recreated, the replacement
tree is never selected for mutation and the old owner fails closed when it
detects the mismatch. This does not claim atomic prevention of a hostile
same-UID rename in the instant between a name check and an fd-relative syscall;
that actor is inside the local-user trust boundary, and a detected post-phase
mismatch remains an explicit conflict with its recovery journal retained.

`Apply` compares the authority ID, both catalog digests, and revision before
rendering. It then requires a currently verified, available Config1
shared-visual authority.
It returns `ControlledByHyprShelld` when that authority is unavailable or
unverified, even when the last verified border or spacing policy was an
override. A current group synchronization override permits divergent saved
values for that group. Synchronized-value divergence or a missing or altered
exact protected maximized-window rule also returns
`ControlledByHyprShelld`. It returns before any generation is prepared or
activated. Apply
verifies every generated file and manifest, then asks the activation executor
to satisfy the strongest required mode across the snapshot: `reload`,
`restart`, or `session`. The installed live executor confirms only `reload`;
`restart` and `session` return
`ActivationRequired` before the stable entrypoint is changed. They remain
visible through `RequiredActivation` and are never weakened to a reload. Only a
confirmed activation is committed as `AppliedRevision` and `GenerationDigest`;
abort retains the prior managed entrypoint, generation, last-good snapshot, and
applied tuple. Desired state remains saved, and `RequiredActivation` reports
`none`, `reload`, `restart`, or `session` for the pending difference. Enabled
broker-dependent bindings and UWSM environment changes remain fail-closed in
this slice rather than being rendered as invented shell commands. Any generic
`bindings` or `submaps` collection difference is Restart-required in both
directions. Exact unchanged collections do not elevate another delta, and
Recovery can remain Reload only when both collections exactly match the applied
baseline. This classification adds no shortcut editor, broker method, restart
executor, or live action.

Apply also verifies managed cross-field safety before staging. The check
includes an explicit Apply of an already-current generation, which otherwise
uses an idempotent shortcut. An unsafe target returns `VerificationFailed`
without rendering, publishing a generation, writing a pending transaction, or
changing the applied tuple.

Reload activation is bound to one exact running Hyprland instance. Compositord
resolves the current instance signature before each prepare from the bounded
systemd user-manager environment lookup (with its startup environment only as
an unavailable-provider fallback), then pins that signature for the whole
proof. It validates the runtime tree, lock PID, socket peer credentials, Lua
config provider, compatible `0.56.x` runtime, default config path, and absence
of `--safe-mode`; it never enumerates instances or selects the newest one.
Before publishing a target it connects to socket2, reloads the unchanged
baseline, observes the exact
`configreloaded` boundary, and requires an empty JSON `configerrors` array. This
both proves that the event connection is accepted and establishes a clean
rollback baseline without evaluating Lua or changing the entrypoint.

After atomic publication, an ordinary managed update reloads Hyprland and must
observe, in order, the generated exact
`custom>>hyprshelld:<activation-nonce>` proof and the following
`configreloaded` event. Adoption uses Hyprland's full config reset so a newly
created Lua entrypoint can replace a previously selected legacy provider. In
both cases the reload reply must succeed, the exact process identity and target
entrypoint must remain unchanged, and a subsequent strict JSON `configerrors`
query must be an empty array. A successful reload reply without the exact nonce,
or a nonce followed by any config error, is not convergence.

Rollback restores the exact journaled prior entrypoint before it aborts the
authority transaction. A prior managed generation must emit its own exact
nonce and finish with empty config errors. An unmanaged rollback instead must
restore the exact prior bytes or absence, reselect the exact journaled baseline
config provider, emit the generic reload boundary, and finish with empty config
errors. Errors from the failed candidate are allowed while rollback is being
prepared; the empty-error requirement applies again after the prior baseline
has been restored.

If the `committing` marker definitely was not published, compositord rolls live
activation back before aborting the prepared transaction. Once its atomic
publication may be visible, compositord never guesses that it is absent: a
parent-directory sync failure remains unavailable/conflict for startup
reconciliation, just like a fully durable one-way marker. This prevents a
rollback from contradicting a commit record that may survive a crash.

The durable live-activation journal bridges entrypoint publication and the
authority transaction across service crashes. On startup, a journal whose
target differs from the authority's applied generation is rolled back and
proved before cleanup. A journal whose target equals the applied generation is
never rolled back; compositord requires the exact target entrypoint, finalizes
ownership durably, and then removes the journal. If the stable path matches
neither journaled side, or ownership finalization fails after an authority
commit, the service exposes unavailable/failed authority with management
`conflict` and keeps the journal for deterministic reconciliation.

`Recover` is an explicit rollback-as-new-state operation. At the caller's
current revision it copies the last successfully applied content into exactly
the next desired revision, prepares a new immutable generation, and activates
that exact content. It never decrements or reuses a revision, never adopts an
unmanaged entrypoint, and never silently discards current bytes. Recover is
intentionally exempt from the shared-visual ownership gate so it can restore
the whole-compositor last-known-good state. Normal reconciliation then reasserts
the current shared-border and shared-spacing policies and the exact protected
maximized-window rule.
The recovered last-good content must also satisfy current managed cross-field
safety. An unsafe recovery target returns `VerificationFailed` before a new
generation or pending transaction is created. Safety is evaluated against the
recovery target rather than current desired state, so a safe last-good snapshot
can still repair unsafe desired state.
Startup recovery only reconciles an interrupted transaction; it does not invoke
this public rollback operation.

The installed backend performs the bounded live Reload protocol above; it does
not restart the compositor or sign out the user. For an already managed
baseline, `Apply` can verify the reloadable projection now and prepare a
separate immutable generation containing the complete Desired snapshot for the
next normal compositor startup. The managed loader retains the current
instance's startup-only settings across reloads and selects the prepared
generation at the next startup. Partial activation never replaces whole
Desired with that reloadable projection. Initial adoption still requires its
existing activation and safety checks; staging is not implicit adoption.

`StagedRevision` and `StagedGenerationDigest` identify the prepared complete
snapshot; zero and an empty digest mean none. `SessionConfigurationState` is
`unavailable`, `verified-reload`, `staged`, or `observed-at-startup`. Staging is
not proof that all desired settings are active: the verified projection and
the complete staged snapshot can have the same revision but different
contents. An authenticated instance-local selection marker and empty runtime
configuration errors distinguish observed startup selection from verified
reload. A missing or unsafe marker in an unknown new instance cannot establish
a reload baseline. Clients must compare the complete staged tuple and state,
not infer full activation from revision equality alone.

Display discovery and preview use a narrower live contract.
`GetConnectedDisplays` opens a fresh authenticated session and returns filtered,
canonical topology JSON rather than forwarding Hyprland's reply. A display
profile is bound to that topology digest, covers every connected connector
exactly once, and leaves at least one enabled non-mirrored output. Compositord
merges those exact connector records after untouched offline and
description-selected desired records, so disconnected profiles are preserved
and the live connector rules retain Hyprland's winning order.
Hyprland 0.56 does not expose a reliable physical-versus-virtual classifier in
this IPC reply, so the guarantee is deliberately an enabled connected output,
not a claim that the output is a physical panel.
During `awaiting-confirmation`, discovery returns the cached exact post-proof
topology and its original observation time instead of opening another blocking
runtime query; failed or reverting reconciliation is unavailable.

`GetConnectedInputDevices` is a separate authenticated read-only authority.
It performs a fresh bounded `j/devices` query under the configured reviewed
Hyprland 0.56.x policy and returns only a canonical v1 inventory plus its
observation time. The public records contain the session-assigned selector,
coarse observed kind, and nullable reported active-keymap text; pointer
addresses and other raw runtime fields never cross D-Bus. The opaque inventory
digest is bound privately to the authenticated runtime identity, instance
addresses, and a random compositord-process epoch, and excludes active-keymap
diagnostics. The selector is diagnostic session identity rather than stable
hardware identity.

Input-device discovery does not require an available desired snapshot, managed
entrypoint ownership, activation filesystem binding, or successful activation
finalization. It is rejected before a runtime query while a display
confirmation capability still exists or its durable commit is active. A
terminal failed state without a retained capability does not permanently block
later discovery. No old device inventory is cached or returned as current.

`PreviewDisplayConfiguration` is permitted only from an exact current managed
baseline inside one expected authority and revision. Pending next-sign-in
changes block preview until the complete desired generation is observed;
afterward preview and restoration use that observed baseline. It stages a monitor-only
N+1, activates and proves the realized
topology, but leaves desired, applied, and last-good authority at N. The
complete merged preview target must satisfy managed cross-field safety before
rendering or publication; an unsafe target returns `VerificationFailed` without
creating a confirmation capability. The initiating unique bus owner alone
receives the 128-bit token and may recover an
ambiguous reply through `GetPendingDisplayConfirmation`, which also returns
the authority ID that binds the capability; no readable property exposes the
token. Confirm and Revert compare the expected authority ID and expected
preview revision before using their private capability; explicit shared-border
and shared-spacing retry compare the expected authority ID and current desired
revision. While the server-owned monotonic deadline is active,
`ManagementState` is `preview`, ordinary mutations fail `ConfirmationPending`,
and owner loss, timeout, runtime/topology drift, or explicit Revert restores N
before aborting the prepared transaction. Confirm reopens a fresh authenticated
runtime session and repeats the topology and realization proof. As soon as the
authority commit may exist, the service revokes the rollback capability and
publishes non-actionable `committing`; a finalization failure then remains
unavailable/conflict for startup roll-forward and is never contradicted by a
late timer or Revert.

Shared window-border synchronization consumes Config1 directly. A verified
`SyncHyprlandWindowBorders=true` projection derives only
`general:border_size` (zero when the shell border is disabled, otherwise the
shell width) and `decoration:rounding` from the shared shell border radius.
Compositord clones the canonical desired snapshot, preserves every unrelated
surface, and removes either override when the derived value equals the protected
catalog default. It uses the existing whole-snapshot CAS and applies only an
exact revision that this reconciliation created while the entrypoint is already
managed; it never adopts. A display confirmation defers reconciliation.

`SharedBorderSyncState` is one of `unavailable`, `override`, `pending`, `saved`,
`current`, or `failed`. `SharedBorderSourceRevision` is the exact verified
Config1 revision and is zero while that source is unavailable. Source loss does
not rewrite or roll back the last live compositor configuration. A failed
effective tuple does not poll. It retries only after the effective Config1
synchronization policy or derived compositor border values change, compositor
authority changes, or an explicit `RetrySharedBorderSync` call. A verified
Config1 projection Revision-only change that leaves the policy and values
identical advances `SharedBorderSourceRevision` but does not retry. While
synchronization owns the two values, unrelated whole-snapshot replacements
remain valid only when they preserve both resolved values; disabling
synchronization is the explicit override. `Apply` and
`AdoptManagedConfiguration` require a current verified Config1 projection
before preparation or activation even when the last verified policy was an
override. Once verified, they enforce synchronized-value preservation unless
that current projection explicitly disables synchronization. `Recover` remains
exempt as whole-compositor recovery, after which enabled synchronization
reasserts the current shared border projection as a new normal CAS/apply
operation.

Shared window-spacing synchronization derives only global `general:gaps_in`
and `general:gaps_out`. Inner spacing becomes all four `gaps_in` sides. Outer
spacing becomes `gaps_out` in top, right, bottom, left order with a zero top
side so the Bar reservation is not counted twice. Absent overrides resolve to
the authenticated catalog defaults, and synchronized values equal to those
defaults are elided. `float_gaps`, `gaps_workspaces`, and layout-specific gaps
remain outside this authority.

Compositord also owns exactly one final protected workspace rule with ID
`hyprshelld.internal.shared-spacing.maximized` and selector `f[1]`. Its sole
override is zero `gaps_out`. The ID and selector are admitted only as the exact
protected record, and ordinary global-spacing override does not remove it.
Replace, Apply, and adoption fail closed unless the candidate contains this
exact unique final record. Whole-compositor Recover is the exception and is
followed by normal reassertion.

`SharedSpacingSyncState`, `SharedSpacingSourceRevision`,
`SharedSpacingSyncError`, and `RetrySharedSpacingSync` mirror the border status
vocabulary and lossless source revision. Border and spacing retain independent
status and error attribution, while one coherent Config1 projection lets their
edits coalesce into at most one whole-snapshot CAS and one verified reload. A
revision-only source change advances both source revisions without retrying an
unchanged failed effective tuple.

Both explicit retry methods require and retain the exact current authority ID,
revision, catalog digest, and action-catalog digest. That complete tuple is
rechecked immediately before any Desired write. A token captured before an
authority rotation, catalog change, or intervening desired-state change cannot
re-enter either retry path.

`LoadState` is one of `normal`, `recovered`, `defaulted`, `unsupported`, or
`unavailable`. The current Compositor1 runtime also reports `missing-generation`
when it needs a recovery choice. A `shortcut-update-failed` warning means the
inherited Super+Q shortcut could not be refreshed automatically. The installed
binding may still force quit applications. A failed preflight is retried at
the next sign-in. A failed reload requires an explicit apply. The warning
leaves editing available and clears after a successful apply of the corrected
generation.
`ApplyState` is one of `unavailable`, `inactive`, `current`,
`retained`, or `failed`; in-progress staging is never published. An
`AppliedRevision` of zero is interpreted only with `ApplyState` and
`GenerationDigest`, because revision zero may itself be active. Unknown future
values are treated as unsafe.
`EntrypointDigest` is the exact digest of a safely read regular entrypoint and is
empty when absent or unsafe. Config-root changes and every mutating call
re-probe the path, so an empty property value is never treated by itself as
proof of absence.

Compositor errors have these meanings:

- `Unavailable` or `ReadOnly`: no authoritative snapshot or writable leased
  transaction is available;
- `StaleAuthority`, `StaleRevision`, or `StaleCatalogDigest`: an
  authority-epoch or CAS input changed;
- `InvalidSnapshot`, `RevisionExhausted`, or `PersistenceFailed`: desired state
  could not be validated, did not satisfy a managed cross-field safety rule,
  exhausted its monotonic revision, or could not be durably replaced;
- `ControlledByHyprShelld`: `ReplaceSnapshot` could not prove that its
  candidate preserves synchronized shared-border and shared-spacing values and
  the exact protected maximized-window rule, or `Apply` or
  `AdoptManagedConfiguration` lacked a current verified Config1 shared-visual
  projection, found divergent synchronized values, or found the protected rule
  missing or altered; `Recover` is exempt and normal reconciliation reasserts
  the shared policies and protected rule afterward;
- `AdoptionRequired`: the caller tried to apply or recover before explicit
  ownership;
- `EntrypointChanged`: the stable entrypoint no longer matches the committed or
  caller-supplied digest;
- `ActivationRequired`: the executor cannot confirm the snapshot's required
  reload, restart, or session transition;
- `VerificationFailed` or `ReloadFailed`: the requested activation or recovery
  target did not satisfy managed safety, staged bytes failed verification, or
  the live executor did not confirm the exact reload, rollback, or empty-error
  proof;
- `RuntimeUnavailable` or `UnsupportedVersion`: the authenticated compositor
  runtime could not be queried under the reviewed version contract;
- `InvalidDisplayProfile`, `DisplayScopeConflict`, or
  `DisplayTopologyChanged`: a display profile, its exact managed baseline, or
  its fresh connected/realized topology failed the preview contract;
- `ConfirmationPending`, `NoDisplayConfirmation`, `ConfirmationExpired`, or
  `InvalidCaller`: the private display-confirmation capability cannot be used
  for the requested operation; and
- `ApplyFailed`, `RecoveryUnavailable`, or `RecoveryFailed`: the corresponding
  bounded transaction could not complete without weakening its guarantees.

### Restart contract

The dormant Restart ABI authorizes only operation kind `apply` or `recovery`.
`GetRestartPlan` returns canonical plan bytes, plan ID, plan digest, and
disclosure version after binding the client request ID and complete authority,
runtime, preflight, warning, disruption, prior, candidate, and monotonic-deadline
tuple. Plan retrieval is read-only. Restart and repair use one lease-owned
volatile plan cache with at most 64 total unexpired entries, at most 4 MiB of
encoded state, and at most 64 KiB per entry. An unexpired entry is never evicted;
capacity exhaustion returns `PlanCapacity` without a durable write.

`AuthorizeRestart` revalidates and consumes that exact issued entry with durable
acceptance, creates the `prepared-authorized` pending record, and returns its
operation ID and latest canonical active status. Missing, expired, process-lost,
or mismatched plan capability returns `StalePlan` without an effect. For every
request-bearing Restart or repair mutation, durable request-map and tombstone
lookup precedes current-authority CAS. An exact request from an older authority
returns its original operation or result; changed reuse returns
`RequestIdConflict`. There is no public phase-advance, Cancel, or RestartUnit
method.

`GetActiveRestart`, `GetRestartOperation`, and `LookupRestartRequest` expose
durable operation identity without recreating a private receipt. Lookup
`availability` is exactly `active`, `unread-result`, `latest-acknowledged`, or
`tombstone-only`. For `active`, the operation ID and accepted authority tuple
are durable, `payload` is the latest canonical active status, and
`payloadDigest` is its domain-separated status digest. For terminal
availability, `payload` is the exact immutable terminal public status and
`payloadDigest` is its result digest. When `found=false`, every string and byte
array is empty and revision is zero.

`GetRestartResults` returns rows `(sequence, authorityId, revision, operationId,
resultDigest, canonicalStatus)`. `limit` is 1 through 64 and the complete reply
is at most 4 MiB; `hasMore` requires pagination rather than truncation. The
latest acknowledged result is returned explicitly even when no unread result
remains. `AcknowledgeRestartResult` binds the exact authority/revision/operation/
digest tuple and is idempotent for the same tuple. Acknowledgment removes only
the unread slot and retains the explicit latest-acknowledged result.

### Repair-only contract

`GetRepairStatus` remains callable in degraded repair-only mode. It returns
one bounded canonical status document plus `repairId`,
`observedAuthorityKind`, `observedAuthorityId`, `observedRevision`, and
`statusDigest`. The kind is exactly `v1`, `v2`, `absent`, or
`unreadable`. V1 carries its exact revision without an invented authority ID;
V2 carries its exact authority ID and revision; absent and unreadable carry an
empty ID and zero revision. The empty ID never supplies meaning by itself.

`GetExactPriorRestorePlan` has priority whenever the complete previous
authority is provably restorable. Its read-only, strongly warned disclosure
binds the expected repair incident, authority kind, authority ID, revision,
status digest, and client-generated request ID before confirmation. It returns
the plan ID, plan digest, and disclosure version. `RestoreExactPrior`
compares that complete CAS and request tuple again together with the plan tuple,
then permanently tombstones the request before a successful effect can be
repeated. Success reports `restoredAuthorityKind`, `restoredAuthorityId`,
`restoredRevision`, and the already reserved durable `repairResultId` and
`repairResultDigest`; it never starts Hyprland.

`GetResetPlan` is a separate read-only, strongly warned disclosure bound to
the same repair incident, authority-kind tuple, status digest, and
client-generated request ID. It returns a plan ID, plan digest, and disclosure
version only when no complete exact prior is provably restorable.
`ResetAuthorityToDefaults` compares that complete CAS and request tuple again
together with the plan tuple. The request ID appears exactly once and precedes
the plan fields. Reset may rotate the authority only after the complete
descriptor-relative, fsynced archive succeeds. Success creates a random
v2 authority at revision 1, reports `newAuthorityKind`, `newAuthorityId`,
`newRevision`, the durable backup ID, and the already reserved repair-result ID
and digest, claims no Applied or LastGood state, and never starts Hyprland.
Exact-prior availability makes both reset methods fail with
`ExactPriorRequired`.

`LookupRepairRequest` exposes the durable request mapping. Its `availability`
is exactly `active`, `unread-result`, `latest-acknowledged`, or
`tombstone-only`. At durable repair acceptance, `repairResultId` is already
reserved. For `active`, `outcome` is `active`, the authority-kind/ID/revision
tuple is the accepted observed CAS tuple, and `payload` is the latest canonical
active status with its domain-separated `payloadDigest`. This derived active
status is never stored as an immutable result or unread slot. Terminal
availability returns the resulting authority tuple and exact immutable terminal
public result with its result digest. When `found=false`, every string and byte
array is empty and revision is zero.

`GetRepairResults` returns rows `(sequence, repairResultId, repairId, requestId,
outcome, authorityKind, authorityId, revision, resultDigest, canonicalResult)`.
`limit` is 1 through 64 and the complete reply is at most 4 MiB; `hasMore`
requires pagination rather than truncation. The latest acknowledged result is
returned explicitly even when no unread result remains.
`AcknowledgeRepairResult` binds the exact repair/repair-result/authority-kind/
authority-ID/revision/digest tuple and is idempotent for the same tuple.
Acknowledgment removes only the unread slot and retains the explicit latest-
acknowledged result.

Repair methods are served by the same compositord process and store lease. An
empty expected authority ID is accepted only with the explicit `v1`,
`absent`, or `unreadable` kind. V1 still requires its exact revision;
absent and unreadable require revision zero. No second repair daemon or writer
exists.

## Component configuration

ComponentConfig1 is a separate recovery and revision domain owned by configd.
Failure or an unsupported future component snapshot does not unregister core
Config1 or block bar-height reads and writes. Its active file is
`$XDG_CONFIG_HOME/hyprshelld/components.json`; its last-known-good file is
`$XDG_STATE_HOME/hyprshelld/components.last-good.json`.

`Available` means one authoritative desired-state snapshot can be read.
`CatalogAvailable` separately means a complete live ComponentManager1 join is
available for validating writes. Ordinary componentd loss retains the last
authoritative snapshot but makes mutations fail closed. `LoadState` is one of
`normal`, `recovered`, `defaulted`, `unsupported`, or `unavailable`.
When the active snapshot is valid but its recovery file is unreadable or uses
a future format, the active snapshot remains readable while writes are
disabled and the recovery bytes are left untouched. A later successful reload
can restore writability without discarding that last-known-good active state.

`GetSnapshot` returns the complete strict JSON snapshot, its monotonic
configuration revision, and the full catalog digest against which it was last
validated. `ReplaceSnapshot` is the single whole-state compare-and-swap
operation. It checks both the desired-state revision and the live catalog
digest, validates every current component value against manager-owned package
digests and schemas, persists atomically, and only then publishes the new
revision. Caller-supplied digests are equality assertions and never establish
package or schema authority.
Missing packages and package-digest mismatches remain inert, structurally
bounded desired-state records. ReplaceSnapshot cannot edit, delete, advance,
or relocate those dormant records and their instances, except for one explicit
inert adoption of an installed user package: the proposed digest must equal the
exact live catalog entry, its component record must be disabled with no grants,
and every instance and placement must remain unchanged. The normal parser also
validates its new trusted settings schema. Configd may advance a protected
built-in record only through a narrowly pinned, catalog-joined data migration.
Such a migration validates every old instance shape, preserves unrelated state,
increments the configuration revision once, and commits the migrated snapshot
to recovery before active storage. Other unrecognized packages remain dormant
for future package-lifecycle handling.
Dormant numeric values remain canonical JSON numbers and must be finite with a
magnitude no greater than 9007199254740991, so parsing and persistence cannot
silently round an unknown component's retained values.

Component configuration errors have these meanings:

- `Unavailable`: no writable authoritative component state is available;
- `CatalogUnavailable`: live catalog/schema truth is unavailable;
- `StaleRevision`: another desired-state mutation won the comparison;
- `StaleCatalogDigest`: the component catalog changed;
- `InvalidSnapshot`: the proposed complete state violates its structural,
  schema, capability, instance, or placement contract;
- `RevisionExhausted`: the unsigned revision cannot advance; and
- `PersistenceFailed`: active state could not be atomically committed.

## Component runtime

ComponentRuntime1 is the coordinator-owned activation boundary used by
bard. Its plan joins one complete ComponentManager1 catalog generation
with one complete ComponentConfig1 desired-state revision. It never publishes
a partially hydrated host plan or a package path, package QML, or an
author-controlled loader target.

`SurfacePlanRevision` is an opaque unsigned equality token for the complete
normalized plan; zero means no authoritative plan has been produced in this
coordinator lifetime. `SurfacePlanDigest` is the full lowercase SHA-256 of the
exact plan bytes and is empty exactly while the revision is zero.
`SurfacePlanState` is one of:

- `hydrating`: no valid complete plan has been accepted yet;
- `authoritative`: the published plan is joined to the current catalog and
  configuration snapshots;
- `retained`: an earlier authoritative plan remains the last-known-good plan
  while one of its authorities is unavailable or malformed; or
- `unavailable`: no authoritative plan can be served.

`GetSurfacePlan` accepts the caller's expected revision and returns the exact
immutable strict-JSON plan bytes plus their digest. A mismatched token fails
with `StaleSurfacePlanRevision`; revision zero or a missing plan fails with
`PlanUnavailable`. Consumers validate the bytes atomically against both the
returned digest and the installed `surface-plan.schema.json` contract.

Before its first authoritative plan, bard may render only the compiled
first-run built-in plan. Once any authoritative plan is accepted, including an
authoritative empty plan, bard retains that last-known-good authority
while it runs. Losing a catalog or configuration service leaves that authority intact.
Retained, unavailable, malformed, and locally stale plans strip every
third-party instance; protected built-ins may remain. An authoritative plan
may request only factories compiled into bard's built-in allowlist or the
trusted text-pill renderer for `declarative-v1` and `declarative-area-v1`. Declarative plan entries inline
only coordinator-resolved plain text, an optional plain-text tooltip, and a
bounded maximum width. Desired enablement, component settings, output
matching, and bar placement still come from ComponentConfig1. Version one
keeps declarative placements in the active `main` bar layout; other layouts are
dormant for this runtime.

Bard must explicitly authorize the current complete plan before it exposes
any declarative entries. The coordinator writes all renderable declarative
instances to its private runtime-health recovery snapshot in one transaction
before authorization succeeds. The trusted renderer reports success only
after a two-second stabilization window, or reports a bounded render failure.
An eight-second coordinator deadline quarantines the exact component package
digest when activation does not complete. A normal last-screen removal or
graceful bard shutdown cancels the whole plan authorization; an interrupted
activation retained across coordinator restart is conservatively quarantined
without claiming which process caused the interruption. The bard systemd
restart budget is sized so quarantine and a safe-plan restart occur before its
start limit is exhausted.

`RuntimeHealthRevision` is the comparison token for listing and retrying this
state. Runtime-state rows are sorted by component ID and package digest, and
healthy packages are omitted. A probation row has an empty reason and zero
failures. A quarantined row has one of `incomplete-startup`, `timeout`,
`render-failed`, or `protocol-invalid` and a failure count from 1 through
1,000,000. `RetryComponent` removes only the exact quarantined package digest
at the expected health revision. A new package digest starts clean. Unsafe,
unsupported, exhausted, or unreadable health storage enters third-party safe
mode instead of activating untracked content. The recovery snapshot is the
durable commit point; a failed active-file mirror is repaired from its newer
revision on load.

## Unit converter

Bard calls `UnitConverter1.Convert` for a foreground
`declarative-converter-v1` instance in the current authoritative plan.
It supplies the instance ID, plan digest, a fresh request UUID, a direction
(`c-to-f` or `f-to-c`) and a signed integer temperature in thousandths of a
degree. The permitted input range is −100,000,000 through 100,000,000 in
these units. A successful delayed reply contains `status=result` and a
signed integer `milliValue` in the other scale, rounded to the nearest
thousandth. Other statuses are `busy`, `invalid`, `unavailable` and
`cancelled`.

The coordinator owns one foreground conversion at a time. It starts a fixed
worker in a bounded transient service, validates the reply and checks the
instance again before delivery. Bard calls `Close` with the request UUID
when the user dismisses the popout. That UUID is scoped to the requesting
connection. Invalidation of the widget or loss of the visible bar cancels
pending work.

## Plugin permissions

The coordinator exposes `org.hyprshelld.PluginPermissions1` at
`/org/hyprshelld/Coordinator1/PluginPermissions`. Bard identifies an
active area widget by its instance ID and authoritative plan digest on
`Begin`. The coordinator resolves package identity and version from the
catalog. Its token belongs to the requesting bar connection and expires
after 60 seconds. `Respond` handles the trusted prompt and `Complete`
uses a delayed reply to deliver at most one area result within that deadline.
The coordinator requests city accuracy through the XDG Location portal, converts
the fix to a label against the local city catalog, and closes the portal session.
Closing the panel, locking the session,
or invalidating the active plan cancels pending delivery.

Settings reads or resets a decision for an installed package digest.
Configd owns durable allow-while-using and deny records. The coordinator
alone can submit a confirmed decision. Ordinary configuration snapshots
carry no authority for this operation.

Bard can also call `GetManualArea` and `SetManualArea` with an active instance
ID and current plan digest. The coordinator resolves the component ID and
installed digest. Configd verifies the instance and configuration revision
before reading or saving its city label. An empty label clears the record.
Manual entry skips the portal and is stored separately from the access
decision. Resetting permission preserves the user-entered city.

## Component manager

ComponentManager1 exposes one joined catalog containing protected built-ins and
locally installed per-user packages. `ListComponents` returns the complete
sorted ID set and the catalog digest that owns it. A caller passes that digest
to `GetComponent` so metadata and the trusted settings schema cannot be combined
across catalog generations. For either declarative runtime, the caller then passes both
that catalog digest and the entry's exact package digest to
`GetDeclarativeRuntime`. The reply contains only compact canonical JSON for the
manager-validated trusted primitive; it never exposes or asks bard to open
the author-controlled package entrypoint.
`CatalogDigest` is the exact 64-character lowercase hexadecimal SHA-256 of the
catalog entries sorted by component ID. Each entry is framed as an unsigned
64-bit big-endian ID byte length, the UTF-8 ID bytes, an unsigned 64-bit
big-endian package-digest byte length, and the lowercase hexadecimal package
digest bytes. It is an equality token, not a counter.

Origin and removability are derived from the catalog root rather than manifest
claims. For a built-in, `packageDigest` covers the exact manifest and settings
schema bytes. For a user package, it covers every validated regular package
file, including `integrity.json`, using the same length-framed path-and-content
algorithm.

`BeginPackageInspection` accepts an already-open read-only Unix file
descriptor. componentd copies and hashes those bytes into a private bounded
runtime spool before returning a random sender-bound token; it never reopens a
Settings pathname. A short-lived systemd transient helper parses only ZIP
Store/Deflate entries under strict file, expanded-size, path, type, integrity,
and metadata limits. Its normalized report is delivered only to the caller's
unique bus name through `PackageInspectionFinished`. Tokens expire, cannot be
used by another sender, and are consumed by the first install attempt.

`InstallInspectedPackage` commits only the exact reviewed archive digest into
the exact catalog generation shown during review; a concurrent catalog change
fails closed without consuming the inspection. Selecting another package with the same component ID uses
that operation for an update, reinstall, or downgrade. A first install and a changed package version clear previous activation and grants.
Explicit removal also clears permission decisions. Reviewing and installing a
removed digest again leaves it disabled. Reinstalling an identical, still-installed
package keeps its current state. Compatible data-only declarative bar widgets can otherwise be
activated later through ComponentConfig1;
reserved QML, process, and desktop-widget runtimes remain explicitly
unsupported and inert. After an update changes a package digest, the old
component settings remain dormant. A separate explicit adoption snapshot may
advance only to the exact live user-package digest; it must force the proposed
record disabled, clear every grant, and provide settings valid under the new
trusted schema. The old dormant record may have been enabled or granted because
its mismatched digest is already unsurfaceable. Configd preserves every
instance and placement, and adoption never activates the update.
`RemovePackage` is digest- and
catalog-guarded, applies only to user
packages without installed dependents, and removes package bytes while configd
retains any settings and placements as dormant recovery data. There is no
remote repository, downloader, updater, signature authority, or package code
execution in this boundary.

The user catalog is bounded to 511 receipts and 512 MiB of expanded active
package data. At startup, each receipt and installed tree is revalidated. An
invalid receipt or tree is excluded from the published catalog without hiding
healthy third-party packages; its dormant configd state is preserved. Selecting
the same reviewed component again repairs corrupt contents or a missing tree
under safe directory ancestry. Unsafe non-regular receipts, symlinked storage
ancestors, and non-directory storage entries remain rejected and require manual
removal. Package transactions
retain only the committed version, and post-ownership recovery removes bounded
staging/trash leftovers and receipt-unreachable versions from interrupted
transactions.

Component manager errors have these meanings:

- `org.hyprshelld.ComponentManager1.Error.StaleCatalogDigest`: the caller's
  digest no longer identifies the active catalog; and
- `org.hyprshelld.ComponentManager1.Error.UnknownComponent`: the requested ID
  is not present in that catalog;
- `org.hyprshelld.ComponentManager1.Error.PackageDigestMismatch`: the requested
  package generation is no longer installed; and
- `org.hyprshelld.ComponentManager1.Error.RuntimeUnavailable`: the component
  has no manager-validated declarative runtime document.

Package lifecycle errors additionally distinguish invalid descriptors,
unavailable, unknown, expired, or wrong-owner inspections, archive and package
digest mismatches, protected IDs or built-in removal, same-version byte
changes, installed dependents, and persistence failures. The exact typed names
are documented beside their methods in
`org.hyprshelld.ComponentManager1.xml`.

## Change publication and versioning

Changing properties are published together through the standard
`org.freedesktop.DBus.Properties.PropertiesChanged` signal after persistence
succeeds. The project interfaces do not redeclare that standard interface or
duplicate it with interface-specific change signals.

The numeric suffix is the contract's major version. Before the first public
release, an accepted design decision may revise version 1 while its source,
generated bindings, tests, and documentation change together; compatibility
with older pre-release builds is not promised. After version 1 ships,
compatible additions may extend it. Removing or renaming members, changing
signatures or accepted input, changing default or reset behavior, or changing
existing error meaning requires a new bus name, object path, interface, and XML
filename with the next major version.
