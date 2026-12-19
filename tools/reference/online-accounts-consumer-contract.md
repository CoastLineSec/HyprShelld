# Online Accounts consumer contract

This reference defines the boundary between HyprShelld's Online Accounts
authority and applications that use a connected service. The public wire
authority remains
[`org.hyprshelld.Accounts1`](../../interfaces/dbus/org.hyprshelld.Accounts1.xml).
Accountsd owns account metadata, grants, credential renewal and removal; it does
not become an event, message or file-content database.

CalDAV calendar sharing and the explicit Emaild profile handoff are implemented.
The Emaild engine can request an incoming IMAP or outgoing SMTP password
for a mail server or Bridge, or a provider access token for Gmail, Graph
Mail or Fastmail JMAP. Only the verified Emaild application can request
a refresh, open a message or read cached mailbox data. Files connections have
no content consumer.

## Current handoff status

| Service | Current consumer handoff | Consumer state |
| --- | --- | --- |
| CalDAV Calendar | Accountsd publishes exact managed Evolution Data Server (EDS) source descriptors after explicit sharing. Calendard reads those sources through EDS. The bar agenda can read an explicitly selected subset. | Implemented when the qualified managed-calendar backend is present. |
| Google or Microsoft provider-API Calendar | The authorization and bounded calendar-root metadata are retained. No EDS source or event engine is published. | Off; unavailable to Calendard. |
| Email | After an explicit user action, Accountsd publishes an exact non-secret profile binding to Emaild and records foreground-only or background policy. | Off by default. Folder discovery and header sync require an explicit refresh after enablement. |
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

### Bar agenda

Each clock stores only the selected source UUIDs in `sharedCalendars`. An empty
selection skips account discovery in Bard. Settings exposes a separate picker
with the source ID, calendar and account names, color and cache state. The
native client intersects the selection with the current Accountsd snapshot.
The account must still share calendars and have no pending removal. Each source
must have an active policy receipt, online or offline status and no retained flag.

The reader sends one descriptor per child through standard input. The helper
checks the exact EDS binding, visibility, backend capability and policy receipt
before and after reading occurrences. Month queries return dates only. Day
queries add display fields and source identity without mutation tokens.
At most two shared reads run at once per reader with a ten-second total
deadline. Local events and their edit permissions are evaluated independently.
Closing or locking the popout, losing account authority or revoking sharing
clears the affected online results, including cached entries.

## Emaild contract

The account snapshot exposes bounded, non-secret connection metadata so Settings
can explain what was authorized and checked. It is not executable connection
material:

- endpoint login names do not include passwords;
- provider `resourceId` values have adapter-specific meanings and are not a
  universal local binding identifier;
- grant IDs, credential references, scopes, tokens, cookies, protected adapter
  state, local paths and raw provider responses are excluded;
- pre-existing Email connections migrate with Emaild access off;
- Files reports `consumerEnabled=false`, `consumerState=off` and
  `syncHealth=not-running`.

The durable version-1 `EmailConsumerBinding` is distinct from Calendar's
`ConsumerBinding`. It binds an opaque profile and receipt to the exact account,
Email service connection, adapter, credential generations, allowed resource
IDs, reserved identity IDs, activation state and explicit background policy. The
public service-model version 6 projection is secret-free. The native client
validates its closed shape but removes profile IDs, adapter names, receipts and
generations before exposing the presentation map to QML.

Accountsd reconciles active bindings through Email1, starts the fixed Emaild
D-Bus service when needed, pins the unique owner for every reply, and replays
saved active bindings when the owner or Email1 authority becomes available.
Emaild component enablement is a separate authority: Settings preserves the
account binding but prevents enable, pause, removal and background-policy
changes while the component is disabled or its state is unavailable.

Pause and removal are two-phase operations. Accountsd first persists `pausing`
and stops new credential leases, then requires an exact generation-bound
Email1 quiescence acknowledgement before rotating or finalizing the binding.
Unavailable, malformed, unsafe or stale replies leave `pause-unconfirmed`, a
durable non-leasing state that can be retried. Removal asks Emaild to retire the
prepared profile. Empty profiles and disposable mailbox data can be removed. Profiles containing drafts, queued
or unknown submissions, pending mutations, stored items or cache objects become
hidden `off-retained` tombstones. Re-enabling reuses that profile and its local
work. Accountsd never deletes retained Emaild data or claims provider Email
authorization can be disconnected while protected work remains.

The private version-2 credential lease uses a mode-0600 AF_UNIX socket, strict
bounded CBOR envelopes, single-use challenges, exact profile/role/receipt/
generation/request binding and zeroization. Production admission revalidates
the current Email1 owner PID, same UID, root-owned installed executable identity,
systemd user unit/cgroup generation and invocation identity before the vault
read and again before granting. The Emaild client independently authenticates
the current Accounts1 owner on both sides of the response. Wrong identity,
owner replacement, stale binding, replay, oversize input or concurrent pause is
denied. Public D-Bus, QML, logs, arguments, environment, configuration and the
account registry never carry lease bytes. Accountsd handles native
provider renewal and never lends the refresh token. The API role binds the
access token to the provider and account. It has a local lifetime of at most
five minutes, subject to provider expiry. Each password role binds the
protocol, login, host, port, transport security and any required Bridge
certificate pin.

The verified EmailApp1 owner can read GetSyncStatus and save SetSyncSettings
for a specific active profile receipt and generation with background access.
The schedule is independent of account authorization and defaults to Manual.
It resets on a pause, revocation or binding change. SyncStatusChanged carries
no account data. The public snapshot does not contain arrival counts.

Configd may activate the fixed Email1 service when Emaild is enabled and an
empty background hint exists in Emaild's data directory. That hint conveys no
authority. The engine rechecks the active binding and saved interval before
using the existing incoming or API lease path. An automatic check covers
Inbox headers and explicitly included folders. With per-account message text
consent and a verified notification service it may use the same incoming
lease to read one uncached arrival for a plain-text preview. It cannot initiate an
outgoing identity probe, submission, attachment download or flag mutation.
Per-folder IMAP UID or API delivery time baselines and a bounded set of
4,096 recent identifier digests commit with the headers. They suppress initial
and repeated arrivals without keeping a second copy of the message.

GetInboxPreferences and SetInboxPreferences extend the verified window's
schedule interface with notification opt-in and a preview level per profile.
The schedule-only methods remain compatible. Only the verified window can
read the short-lived Open target. Notification keys are random and each
action is consumed once. The engine checks the active receipt, generation,
policy and remaining unread messages again before dispatching the same
provider operations as a foreground edit. A missing confirmation stops the
remaining work without an automatic retry.

SetSnooze accepts only the verified EmailApp1 owner and an active account
binding. It resolves the original folder and message and compares the
expected return time before changing the local deadline. Zero denotes no
snooze. GetUnifiedPage accepts the local `snoozed` role and returns the real
source IDs and `snoozedUntilUtcMs` without a provider paging target.
SnoozedChanged carries no identifiers. Returning mail requires no credential
lease or provider operation. The engine consumes due deadlines before issuing
a transient count through the existing notification policy. Missed banners
are never replayed.

Email1 accepts RequestSync and RequestFolderSync from the verified EmailApp1
owner for an active matching receipt and generation. Foreground work stops
when that owner goes away. The worker commits inventory, selected folder
headers, flags and cursor together for each successful page. GetMailboxPage
and GetUnifiedPage return bounded local pages. The latter includes the
known per-account Inbox counts in `inboxUnread`, independent of search,
pagination and additional alias folders. GetMailbox and GetUnifiedInbox
remain available for existing clients. SetInboxFolder changes only a local
preference for a selectable custom folder. All Inboxes includes these folders
alongside actual Inboxes. All Sent, All Trash and All Junk use server
folder roles. Junk is excluded from inbox alerts and matching API label
copies are hidden in All Inboxes. IMAP follows physical folder membership
even if the server retains a junk flag on a restored message.
A successful activation alone says nothing about synchronization health.
For grouped accounts, the two page methods add a private `conversations`
list. Each entry names same-account page anchors and supplies related header
rows with real source folders, a truncation flag and an optional cached
plain-text preview of the newest member (up to 120 Unicode characters).
No provider thread IDs or reference chains cross this boundary. The
supplement is limited to 100 additional headers for the entire page and
does not affect pagination, search results or unread badges. The older
GetMailbox and GetUnifiedInbox replies omit it. Each read or mutation uses
the original profile, folder and local message ID.

The effective `conversationView` on each profile inherits the application
preference until explicitly changed. SetPreferences accepts an optional
`conversationChanges` map of active profile IDs to booleans from the
verified window. Layout and conversation edits share a revision check
and a single catalog transaction. They do not require background access.

ListSearchFolders checks the selected account receipt and generation before
returning selectable local folder IDs and names. SearchMessages accepts
literal text and filters from the verified EmailApp1 owner. The optional
exclude phrase checks the same headers and, when enabled, cached text.
Exclusions apply before paging. A matching copy under another selectable
label excludes that message in an all-folder search. An optional
profile ID restricts the search to that active profile. A folder ID also
requires its profile. Dates use local midnight boundaries with an exclusive
upper limit on the following day. The engine checks the active bindings at
admission and again before returning a private page of up to 200 rows.
The window requests 100 at a time. Search results include the source folder,
a known attachment indicator and up to 320 UTF-16 units of matching cached
plain text. The window uses the original account and folder for each action.
CancelSearch, replacement queries and owner or authority loss interrupt
outstanding searches. Queries and excerpts never enter GetSnapshot, Searchd,
account configuration or a provider request.

SetVisibleMessage accepts a current profile binding, original folder and
message ID from the verified window. An empty tuple clears the selection.
The engine also clears it on window exit or loss of account authority.
The visibility check applies to preview selection, grouped alerts and
actions. It never writes a read flag or persists the selection.

GetMailboxOptions and SetMailboxOptions require the verified window and
an active profile, binding receipt and generation. Profile schema 25 uses
an independent revision for color, mute, alias, alert times and cache policy.
A write checks every edited folder and applies eviction in the same transaction.
Folder actions still target the original IDs and roles. The application
snapshot exposes a color choice. Only the private options response includes
both local and original folder names, alert times and cache counts.

ListSmartMailboxes, SaveSmartMailbox and DeleteSmartMailbox require the
verified window. Catalog schema 10 stores up to 64 named filters. The engine
assigns the ID on creation and checks the exact revision on edit and delete.
Profiles own their scoped filters by foreign key. Only active profiles and
explicit all-account filters can be listed. Each open runs SearchMessages
with the saved criteria and the current grants. No results are stored.

SetMessageFlags requires the verified application, active profile, matching
receipt and generation, one folder and 1–50 distinct message IDs from it.
Allowed actions are `read`, `unread`, `star` and `unstar`. The engine uses
the existing API or incoming role and checks write access with the provider.
The private reply lists only confirmed local IDs and a result state. Opening
a message never requests a read-status change. Recheck the folder after an
interruption. Retrying a change requires another explicit request.
OrganizeMessages uses the same peer, binding and group bounds. Both page
methods project `filingFolders` with account-local opaque folder IDs, names
and filing roles. The engine resolves unambiguous Archive, Trash, Junk and
Inbox destinations. A caller-selected folder must belong to the same profile.
Only explicit `junk` and `not-junk` actions can enter and leave Junk.
These require user confirmation and always return an empty undoToken.
A separate `not-junk` request restores to that account's Inbox.
The response contains a state, confirmed local IDs and an opaque undoToken.
Undo requires the exact original account, folder and confirmed selection,
including after partial success. A fresh receipt may cover refused rows.
A missing or ambiguous provider result never authorizes a reversal.
Account removal, pause, authority loss and window exit revoke the receipts.
ReadMessage returns the selected message's plain text, optional sanitized
HTML fragment and optional linksJson in a private reply after verifying the
caller and exact account binding. The link list contains at most 24 label and
web address pairs within 64 KiB. Only the application can offer a reviewed
HTTPS destination to the browser after an explicit user action. Opening a cached copy requires no network or credential lease.
CheckAttachments can refresh an older copy on explicit request. DownloadAttachment
requires an opaque ID from that message's inventory. The requester receives
directed progress and a private reply. CancelAttachment stops the identified
request. Downloaded bytes stay in the application until saved, explicitly
copied into a forward or released. The active source account authorizes
the read. The selected From account independently authorizes draft creation.
Emaild uses the existing account lease to discover Gmail send-as entries,
the primary Microsoft Graph mailbox and Fastmail JMAP identities.
On IMAP and Bridge refresh, a separate outgoing lease authenticates the SMTP
login over implicit TLS or mandatory STARTTLS. Only a full email address
authenticated as that login enters the directory. Incoming credentials
alone cannot establish a sender.
The account registry's reserved sendingIdentityIds field stays empty.
GetIdentities, SetDefaultIdentity and SetSignature require the verified Emaild window and
the exact active profile, receipt and generation. SaveDraft accepts a sender
ID and resolves the address locally. Incoming recipients and folder aliases
never register new sending identities. Reply metadata excludes
Bcc and is available only through a private message read.

SaveDraft, GetDraft and ReviewDraft allow an optional formatting string
in the private draft fields. It encodes a compact JSON array of up to 256
ordered, non-overlapping [start, length, style] triples. Offsets count UTF-16
units in the exact plainBody. The style mask uses 1 for bold, 2 for italic
and 4 for underline. Adjacent equal styles combine. An absent field on a full
save clears styles. The body and formatting share a single draft revision.
No raw HTML enters a draft. The MIME encoder escapes text and emits only
supported emphasis tags and line breaks alongside the plain version.

SetSignature accepts a verified sender ID and a plain-text signature of up
to 4,096 UTF-16 units, separate new-message and reply/forward flags and a
placement relative to the quote. Empty text clears it. Only the private
sender directory includes the optional signature. A failed lookup hides it
until verification succeeds. Removal of the sender or replacement of the
grant retires the setting. Saved draft bodies keep their text. The optional
signatureRange belongs to the draft revision and stays out of summaries,
outbound MIME and provider settings.

ListTemplates, SaveTemplate and DeleteTemplate require the verified window
and an exact active binding. Profile schema 22 stores up to 64 local
templates per profile. A template contains a UUID, revision, unique name
(80 UTF-16 units), subject (998 units) and plain text (32,768 units).
Names use Unicode case folding for comparison. SaveTemplate accepts only
these five fields. Revision zero creates a template. Updates and deletions
require the exact current revision. Successful calls return the private
profile list, never a public snapshot of the text. The window starts a new
draft from the subject and body with the current sender's signature policy.
Templates count as retained local work when account access is removed.

GetRecipientHistory and UpdateRecipientHistory require the same verified
window and active binding. The private result carries the profile ID, enabled
state and up to 200 recent mailbox strings. Remembering is on by default.
The update actions are enable, disable, clear and forget. Only forget takes
an address. No method accepts a new recipient to remember.

After a confirmed Sent copy, the engine reads only the reviewed To and Cc
fields before removing the draft. A separate transaction remembers the
addresses after completion commits. A history write failure cannot reopen
the Outbox entry. Disabled history is hidden and stops collecting. A new
binding clears old suggestions and preserves the account’s opt-out.

The composer matches candidates locally and checks duplicates against all
three fields. Queries and exclusion keys stay in the editor. The history
contains no contact records or provider credentials. The field accepts
mailbox strings independently of their source so a separate Contacts app
can supply candidates without giving Emaild access to contact sync.

ReviewDraft, QueueDraft, ListOutbox, RetryOutbox and CancelOutbox use the same
verified window and exact active binding. Review and queue validate the saved
revision and resolve the sender against the local account directory. Only
the private review includes Bcc and attachment metadata in this workflow.
The Outbox list omits Cc, Bcc, sender addresses, message text and file names.
An identity refresh can invalidate a queued sender. Rechecking requires explicit
action. A replacement grant can recover local work under the same profile by
returning it to drafts. It cannot retry the previous grant's queue entry.

Preparing MIME for a verified sender uses only the reviewed draft and the
active account’s local identity directory. Preparation never obtains a new
credential lease. Neither the delivery envelope nor the prepared bytes are
exposed on Email1. The engine checks the grant and reviewed message again
before reserving an attempt. Only a matching attempt may record an outcome.
The loopback delivery fixture is confined to tests.

Gmail API, Microsoft Graph, Fastmail JMAP and SMTP support submission.
ReviewOutbox reveals the reviewed sender, subject, recipient fields and
file count to the verified application. SendOutbox or ScheduleOutbox consumes
a two-minute, single-use confirmation bound to that peer, profile, grant
generation, queue entry and current schedule ID. A scheduled entry only
accepts a new schedule or CancelScheduledOutbox with the matching ID.
Delivery requires background permission at approval and at submission.
The engine stores the UTC minute and selected zone locally and rechecks
the reviewed sender and message before consuming the schedule. A missed
time requires review. OutboxChanged carries no message or account data.
CheckSubmission cannot send. It may finish filing a confirmed submission
in Sent. Delivery and status checks use the per-profile worker and the
lease for the requested role. No operation accepts provider URLs, MIME, sender IDs,
envelopes or remote message identifiers. The worker verifies the exact address
with the provider before upload. Gmail uses the existing `gmail.modify`
grant. Its private upload includes Bcc addresses. Fastmail receives blind
recipients through the JMAP envelope. Graph verifies the primary address
with delegated `User.Read` on `/me`. Existing mail grants can renew without
adding this permission. Explicit reauthorization enables the lookup. The
Microsoft draft can retain Bcc. The worker verifies its recipient groups and
stores the immutable item ID before sending. Each API transport records a durable
checkpoint before the send request. A lost response permits a status lookup
without replay. Raw responses and recipient delivery details stay private.
Remote content remains blocked.

SMTP submission requires a fresh outgoing lease and reauthentication of
the reviewed address. The worker checkpoints the Message-ID before sending
the body. Bcc stays in the envelope. Sent synchronization uses the incoming
lease and a unique selectable `\Sent` folder. Only a confirmed SMTP acceptance
and an empty search permit one IMAP APPEND of the reviewed MIME. Bridge
and uncertain submissions only search. Checking status never requests
an outgoing password or repeats SMTP delivery.

## Files boundary

A future Files application may observe the non-secret connection state only to
explain why a service is unavailable. It must not connect from snapshot fields,
claim content is available or turn authorization into background work. There is
no Files consumer profile, mount, file engine or credential-return method.

Before Files can be enabled, its application/data-engine slice must add and
qualify a typed binding, exact generation/receipt, private credential delivery,
separate synchronization health, pause/quiescence and retained-dirty-data
semantics, owner/restart failure behavior and synthetic secret-sentinel tests.

## Compatibility rules

The JSON envelope is version 1. `serviceModelVersion` currently progresses from
1 through 6; an absent service-model version is the legacy Calendar projection.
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
| Emaild binding, replay, two-phase pause and safe retirement | [`accounts_service.cpp`](../../src/accountsd/accounts_service.cpp), [`email_consumer_bridge.cpp`](../../src/accountsd/email_consumer_bridge.cpp), [`Accounts1 XML`](../../interfaces/dbus/org.hyprshelld.Accounts1.xml) | [`account_store_test.cpp`](../../tests/account_store_test.cpp), [`accounts_service_test.cpp`](../../tests/accounts_service_test.cpp), [`email_consumer_bridge_activation_test.cpp`](../../tests/email_consumer_bridge_activation_test.cpp), [`accounts_client_test.cpp`](../../tests/accounts_client_test.cpp) |
| Private Emaild credential lease and secret-free public boundary | [`email_credential_lease_server.cpp`](../../src/accountsd/email_credential_lease_server.cpp), [`email_credential_lease_client.cpp`](../../src/emaild/email_credential_lease_client.cpp), [`email_credential_lease_protocol.h`](../../src/email_credential_lease_protocol.h) | [`email_credential_lease_test.cpp`](../../tests/email_credential_lease_test.cpp), secret-sentinel cases in [`accounts_service_test.cpp`](../../tests/accounts_service_test.cpp) |
| Files remains consumer-off and secret-free | [`accounts_service.cpp`](../../src/accountsd/accounts_service.cpp), [`Accounts1 XML`](../../interfaces/dbus/org.hyprshelld.Accounts1.xml) | [`accounts_service_test.cpp`](../../tests/accounts_service_test.cpp), [`accounts_client_test.cpp`](../../tests/accounts_client_test.cpp) |

The actual connected-calendar suites are opt-in because they load a qualified
private EDS build. Configure `HYPRSHELLD_TEST_EDS_BUILD` and run
`accounts-calendar-isolated` plus `calendar-connected-isolated` as described in
the [build guide](../BUILDING.md). A default test run that omits those tests is
not fresh evidence of the EDS data-plane handoff.
