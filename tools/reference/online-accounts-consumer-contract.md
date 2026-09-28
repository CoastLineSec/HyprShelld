# Online Accounts consumer contract

This reference defines the boundary between HyprShelld's Online Accounts
authority and applications that use a connected service. The public wire
authority remains
[`org.hyprshelld.Accounts1`](../../interfaces/dbus/org.hyprshelld.Accounts1.xml).
Accountsd owns account metadata, grants, credential renewal and removal; it does
not become an event, message or file-content database.

Only the CalDAV calendar path has an enabled consumer today. Email and Files
connections are control-plane preparation for later applications, not dormant
content engines.

## Current handoff status

| Service | Current consumer handoff | Consumer state |
| --- | --- | --- |
| CalDAV Calendar | Accountsd publishes exact managed Evolution Data Server (EDS) source descriptors after explicit sharing. Calendard reads those sources through EDS. | Implemented when the qualified managed-calendar backend is present. |
| Google or Microsoft provider-API Calendar | The authorization and bounded calendar-root metadata are retained. No EDS source or event engine is published. | Off; unavailable to Calendard. |
| Email | Accountsd can validate and retain supported IMAP/SMTP, provider-API or official-companion connections. | Off; no mailbox download, send queue, cache or background mail engine. |
| Files | Accountsd can validate and retain supported WebDAV, provider-API, official-companion or experimental connections. | Off; no listing, transfer, mount, offline copy or indexer. |

An authorized and successfully validated connection is therefore only **ready
for a compatible consumer**. It is not evidence that a consumer is enabled or
that synchronization is healthy.

## Authority and observation

Consumers observe the session-bus service `org.hyprshelld.Accounts1` at
`/org/hyprshelld/Accounts1`. They must bind replies and `SnapshotChanged` to the
current unique D-Bus owner. A signal from another sender, a stale reply from a
previous owner, or an unbound in-process reply is not authoritative.

The snapshot has no monotonic revision. The native
[`AccountsClient`](../../src/qml/HyprShelld/Client/accounts_client.h) uses an
observation counter and exact-owner reads to retire racing replies. New native
consumers must reuse that observer behavior rather than adding an independent
JSON parser with weaker ownership checks. A well-known bus name, executable
name or application label is not a cryptographic identity or a sandbox against
another process running as the same Unix user.

These states have separate meanings:

- `available` means a bounded snapshot from the accepted owner parsed
  successfully;
- `storeReady` means the account registry is usable as current authority;
- service `readiness` describes build registration or local dependencies;
- `authorization` describes retained service permission;
- `validation` qualifies the most recent bounded connection check;
- `consumerEnabled`, `consumerState` and `syncHealth` describe a separate data
  consumer, if one exists.

A data consumer may treat a snapshot as authoritative only while both
`available` and `storeReady` are true. On owner loss, an incompatible snapshot
or unavailable storage, it must stop admitting provider mutations. It may keep
the last validated projection solely to label retained downloaded data. Offline
is not revocation, and a previous `lastValidated` timestamp is not a fresh
network result.

## Calendard contract

Calendard consumes the native-only `AccountsClient::calendarSources()` list. It
is intentionally not a QML property and is not a credential API. Each descriptor
contains bounded non-secret presentation and binding data:

- stable managed EDS source UID and Online Accounts account ID;
- provider and display labels;
- canonical HTTPS collection URI and login name;
- a random `active:<uuid>` or `paused:<uuid>` policy receipt;
- retained disposition plus a closed observed status and safe error.

Calendard must not enumerate arbitrary EDS sources by prefix or infer authority
from a display label. It validates the descriptor, then requires the actual EDS
source to match its UID, CalDAV backend, URI, login and policy receipt. Remote or
cached mutation additionally requires the qualified backend capability and an
actual writable EDS client. `active` is admission to the managed backend, not an
upload receipt.

Accountsd is the only credential owner. EDS may call
`RequestCalendarAuthentication(sourceUid)` as a secret-free wake-up. Accountsd
revalidates the saved source, connection and current credential generation and
delivers credentials directly through the native EDS mechanism. The boolean
reply means the request was admitted, not that authentication succeeded. No
password or token is returned to Calendard, QML or the D-Bus caller.

When authority disappears, Calendard retains already loaded events and the last
validated source list but disables account-backed mutations. Pausing sharing
retains downloaded events and EDS-accepted offline changes. Removing an account
first waits for managed calendar pause, removes owned account credentials, and
parks downloaded calendar state as retained data; it does not erase the EDS
cache or revoke provider-side access.

Disabling or closing Calendard is application lifecycle, not account lifecycle.
It does not pause sharing or remove an account because another compatible
same-user EDS application may still use the shared calendars.

## Email and Files boundary

The account snapshot exposes bounded, non-secret connection metadata so Settings
can explain what was authorized and checked. It is not executable connection
material:

- endpoint login names do not include passwords;
- provider `resourceId` values have adapter-specific meanings and are not a
  universal local binding identifier;
- grant IDs, credential references, scopes, tokens, cookies, protected adapter
  state, local paths and raw provider responses are excluded;
- Email and Files report `consumerEnabled=false`, `consumerState=off` and
  `syncHealth=not-running`.

A future Mail or Files application may observe this state to explain why a
service is unavailable, but it must not connect directly from snapshot fields,
claim that content is available, or turn authorization into background work.
There is currently no public credential-return method, consumer profile, mount,
mail engine or file engine to invoke.

Before either consumer can be enabled, its application/data-engine slice must
add and qualify all of the following together:

1. A typed durable consumer binding with a stable opaque profile/source ID,
   exact internal service-connection binding, permitted resource set, consumer
   type and explicit activation state.
2. A generation or receipt that prevents a replaced connection or credential
   from inheriting old work or write authority.
3. A fixed first-party adapter or engine with a direct credential callback.
   Credentials must not be returned through a generic D-Bus, QML, command-line,
   environment or configuration API.
4. Separate connection, consumer and synchronization health. Provider
   authorization alone must leave the consumer off.
5. Admission stop and quiescence acknowledgement for pause, service disconnect
   and account removal. Dirty uploads, outbox items and drafts are retained until
   explicitly resolved; a timed-out send or upload has an unknown remote outcome.
6. Owner-loss, vault-lock, dependency-loss, reconnect, replacement, crash and
   restart behavior that fails closed without disabling unrelated services.
7. Synthetic adapter coverage for activation, generation replacement,
   pause/remove races, secret sentinels and retained dirty data before any live
   provider claim.

The existing durable `ConsumerBinding` is Calendar-specific despite its generic
name: validation currently admits only `eds-calendar` bindings with Calendar
source records. It must not be overloaded with a fake Mail or Files binding.

## Compatibility rules

The JSON envelope is version 1. `serviceModelVersion` currently progresses from
1 through 5; an absent service-model version is the legacy Calendar projection.
The current native client accepts only those known versions.

Unknown additional object members and unknown service names are additive and
must be ignored rather than exposed as trusted fields. Missing or malformed
known members are incompatible. New optional fields can remain additive, but a
new required shape, a changed meaning, or an added value in a closed status/error
vocabulary requires a coordinated service-model version. Client support must
land before a server begins emitting that version. An older running client will
reject a future version and make the consumer unavailable; that fail-closed
behavior must not be weakened to preserve availability.

Account ID plus service kind identifies the one current service connection of
that kind for presentation. It is not an operation generation. Future consumer
work must bind internally to the exact durable service connection and current
credential generation without publishing grant or credential IDs.

## Evidence map

| Boundary | Implementation | Synthetic evidence |
| --- | --- | --- |
| Exact service owner and bounded snapshot parsing | [`AccountsClient`](../../src/qml/HyprShelld/Client/accounts_client.cpp) | [`accounts_client_test.cpp`](../../tests/accounts_client_test.cpp), [`accounts_dbus_test.cpp`](../../tests/accounts_dbus_test.cpp) |
| Calendar source/grant publication, authentication, pause and removal | [`calendar_bridge.cpp`](../../src/accountsd/calendar_bridge.cpp), [`accounts_service.cpp`](../../src/accountsd/accounts_service.cpp) | [`accounts_calendar_test.cpp`](../../tests/accounts_calendar_test.cpp), [`accounts_eds_module_test.cpp`](../../tests/accounts_eds_module_test.cpp) |
| Calendard descriptor, backend receipt and mutation gates | [`calendar_controller.cpp`](../../src/calendar/calendar_controller.cpp), [`accounts_handoff.cpp`](../../src/calendard/accounts_handoff.cpp) | [`calendar_connected_test.cpp`](../../tests/calendar_connected_test.cpp), [`accounts_handoff_test.cpp`](../../tests/accounts_handoff_test.cpp) |
| Email and Files remain consumer-off and secret-free | [`accounts_service.cpp`](../../src/accountsd/accounts_service.cpp), [`Accounts1 XML`](../../interfaces/dbus/org.hyprshelld.Accounts1.xml) | [`accounts_service_test.cpp`](../../tests/accounts_service_test.cpp), [`accounts_client_test.cpp`](../../tests/accounts_client_test.cpp) |

The actual connected-calendar suites are opt-in because they load a qualified
private EDS build. Configure `HYPRSHELLD_TEST_EDS_BUILD` and run
`accounts-calendar-isolated` plus `calendar-connected-isolated` as described in
the [build guide](../BUILDING.md). A default test run that omits those tests is
not fresh evidence of the EDS data-plane handoff.
