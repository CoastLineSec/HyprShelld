# Emaild requirement coverage

This record covers the Emaild application, its engine and its use of Online Accounts.
It includes account handoff, local drafts, manual folder refreshes,
scheduled Inbox checks, explicit read and star changes, filing and Undo, formatted reading, offline copies and
received attachment downloads, Outbox recovery, message preparation and
submission through Gmail, Microsoft Graph, Fastmail JMAP and encrypted SMTP.
A row marked **Implemented** has a product path and focused automated evidence.
**Implemented prototype** identifies a bounded source path with synthetic
coverage whose installed-system boundary still needs live qualification.
**Implemented; source-audited** distinguishes a code-path audit from a runtime
sentinel. **Deferred** and **Deferred safely** mean that the operation is not
enabled; the latter also names the fail-closed boundary. **Intentionally
unsupported** records an operation that this component must not perform.

No real provider account, credential, mailbox, message or recipient was used
for this qualification. Provider interoperability and live sign-in remain
separate acceptance work.

## Qualification baseline

| Contract | Foundation baseline |
| --- | --- |
| Email service | `org.hyprshelld.Email1`, interface version 1 |
| Online Accounts | Registry version 11 and service-model version 6 |
| Local storage | Catalog schema version 10 plus isolated profile schema version 29 |
| Product processes | On-demand `hyprshelld-email` window and background `hyprshelld-emaild` engine |
| Credential channel | Private, bounded AF_UNIX lease protocol version 2 with endpoint and transport binding. No public D-Bus method returns credentials. |

## Automated qualification

Run `emaild-api-mail`, `emaild-imap-sync`, `emaild-sync-coordinator`, `emaild-mailbox-service`,
`email-credential-lease`, `emaild-storage`, `email-client` and `qml-email-basic`
for the mailbox path. The [loopback server](../../tests/fixtures/emaild/imap_server.py)
uses temporary certificates and synthetic messages. It rejects unbounded fetches, unexpected
body requests and writes outside the selected scenario. Flag tests exercise a
writable selection, a bounded UID STORE for a single system flag and a UID
FETCH of the resulting flags. The read-only fixture must see no STORE.
An explicit read permits BODYSTRUCTURE and scoped BODY.PEEK requests for
text and HTML. A separate file request checks the structure again and fetches
only the selected section. The end-to-end test exercises the
Email1 adaptor, client, worker, encrypted IMAP session and persistent cache.
It substitutes a synthetic lease and test peer identity. Separate tests
exercise lease admission, cancellation and account replacement.

SetMessageFlags accepts only absolute changes. The [client](../../src/email/email_client.cpp)
groups at most 100 selected headers by source account and folder. Each group
contains up to 50 opaque IDs. The [coordinator](../../src/emaild/imap_sync_coordinator.cpp)
resolves those IDs before leasing access, then commits just the confirmed
subset. The [cache](../../src/emaild/email_storage.cpp) checks the binding and
message identities again and changes the flag and unread counts atomically.
API copies with the same native ID share changes within one account. IMAP
UIDs are scoped to the selected folder and UIDVALIDITY. Only a membership
sync adds or removes rows in a filtered label. Timeouts and access failures
never trigger a background write or an automatic retry.

OrganizeMessages handles one source folder at a time. The client checks
the entire selection against the current page and the engine checks each
group against the live binding and folder inventory. The [shared folder
rules](../../src/email_organization.h) limit the actions shown by the window
and accepted by the coordinator. The engine supplies the destination for
Archive, Trash and Restore to Inbox. Explicit folder IDs resolve only in
the source account. The one-use Undo receipt belongs to the current window
and active generation. It maps only verified moves and keeps provider IDs
and prior memberships inside the engine. There is no automatic retry.

Each confirmed move copies its offline text, reply headers and keyword state
to a destination header under its verified UID, then removes memberships
that have ended. The database checks the original source and destination
again and updates counts in the same transaction. The client reloads the
current page before selecting any remaining failures. Missing or conflicting
acknowledgments require a folder sync. A failed local commit after remote
acceptance is also uncertain.

An explicit ReadMessage request uses the actual profile, receipt, generation,
folder and message even in combined mailboxes. The engine resolves the provider
identifier internally. Upgraded API headers without that identifier need a
fresh folder sync. The authorized window receives text in a directed method
reply. Snapshots, list pages and public signals carry no message bodies.
The [reader](../../src/email/EmailReader.qml) uses a read-only text control
and an optional isolated HTML view. A successful reply includes plainText and
may include a filtered htmlText fragment. The [client tests](../../tests/email_client_test.cpp)
exercise selection and ownership changes while a read is pending.

The selected message's private read result can include separate To, Cc,
Reply-To and conversation fields. Profile migration leaves old merged
headers unclassified until refreshed. Graph pagination URLs from the
old projection expire at migration. IMAP reads an explicit field list
with BODY.PEEK. The window keeps reply metadata in C++ and passes only
a message ID, destination draft scope, optional sender ID and selected attachment IDs from QML.
A successful creation is a revision-one interrupted draft. Thread IDs stay
with that draft across autosaves and are available on private retrieval
and local MIME export. The account binding determines identity. There is
no sender override from an incoming header or a file.

The [sender directory](../../src/email_identity.h) contains at most 100
unique concrete addresses per active binding. Identity lookup runs once on
a normal folder refresh, after the mail page succeeds. A lookup failure hides
cached choices while retaining the local preference for a later successful
refresh. An authoritative removal clears that preference. A draft stores
the opaque identity ID and the address resolved by the engine. Recovery can
display a withdrawn address without making it selectable for new drafts.
Only the private editor methods expose those addresses. Local MIME exports
continue to omit From and Bcc.

[Signature preferences](../../src/email/EmailSignaturePreferences.qml) apply
to one verified address and active binding. Automatic insertion runs in the
new composer or before the first reply or forward checkpoint. Draft text
includes the signature, so recovery, export and submission never append one.
An optional [range](../../src/email_signature.h) tracks the untouched block
for sender changes. The editor drops tracking on a manual edit. Run
`emaild-storage`, `emaild-mailbox-service`, `email-drafts` and `qml-email-basic`
to cover migration, private writes, recovery and editing.

The [composer](../../src/email/EmailSpelling.qml) sends only subject and body
text to the editor's local [Enchant worker](../../src/email/email_spelling.cpp).
The language choice belongs to the device. Only explicit additions reach
the personal word list. Run `email-spelling` with the Hunspell provider for
isolated dictionaries, Unicode offsets, persistence and failed writes.
`qml-email-basic` exercises corrections, stale results and draft autosave.

The [MIME writer](../../src/email_mime.cpp) is shared by local draft export
and [outbound preparation](../../src/emaild/outbound_message.cpp). Only the
engine resolves a concrete From address for delivery. It generates the date,
Message-ID and multipart boundary from the original queue timestamp and
opaque queue identity. It records whether envelope addresses require SMTPUTF8.
Canonical MIME omits blind recipients. Reply headers follow
[RFC 5322 section 3.6.4](https://www.rfc-editor.org/rfc/rfc5322.html#section-3.6.4).

Profile schema 29 records separate one-way mailbox fingerprints for folder
inventory and sender verification. The first successful check after upgrading
establishes that evidence for the current receipt. After a receipt change,
the sync coordinator must verify the same mailbox before restoring folder
choices and snoozes. Restoring a signature or default From address also
requires a verified sending identity. The fingerprint never authorizes mail
access. See the [upgrade tests](../../tests/emaild_storage_test.cpp) and
[mailbox identity tests](../../tests/emaild_sync_coordinator_test.cpp).

Profile schema 24 adds local snooze deadlines for received Inbox messages.
Stored references follow the original mailbox membership and active binding.
Aliases of a native message share one deadline. The local Inbox projections
exclude snoozed messages before pagination. Provider inventory and flags stay
unchanged. A timer restores due messages independently of provider workers.
Startup and resume reconcile missed deadlines. Only committed returns from
accounts with notifications enabled contribute to a transient count.

Profile schema 23 stores an optional schedule per prepared Outbox entry.
Existing entries acquire no delivery approval during migration. The engine
selects the earliest unheld deadline per active account, independently of
Inbox refresh. Each change replaces the schedule ID under a fresh review.
The worker must consume that ID in the same transaction as the submission
attempt. The claim rechecks the current grant, sender, digest and delivery
minute. Missed times and invalidated approvals require review. The login
hint contains no mail data. Run `emaild-authorization` for restart, sleep,
offline and cancellation races, and `emaild-api-mail` and `emaild-smtp-send`
for scheduled provider submissions with synthetic accounts.

Catalog schema 8 stores the app-wide Undo Send delay in seconds. The
revisioned preference accepts 0, 5, 10, 20 or 30 and defaults to 10.
Only the verified mail application can change the delay. Legacy layout
updates preserve it. The window client holds the exact binding, provider,
Outbox ID and single-use confirmation until a monotonic deadline. Cancelling
drops that intent before returning the queued entry to drafts. The engine
still validates the original review at dispatch. No timer or confirmation
is persisted. Interruption before handoff leaves the queue intact, and
provider recovery rules apply once handoff starts.

Catalog schema 9 adds the app-wide missing attachment reminder, enabled by
default. Older preference updates preserve the choice. Only the application
can change it. The composer checks the saved subject and plain text locally
when the reviewed revision has no attached files. Dismissal lasts only for
that review and is never stored.

Profile schema 14 adds a digest over the sender, recipient list and prepared
bytes, plus an exclusive attempt ID. Rebuilding the message must reproduce
the digest. Older queues never acquire a digest on upgrade. The engine
records an unknown outcome before handing the prepared bytes to a transport.
A definitive temporary failure permits explicit rechecking. A permanent
rejection requires a return to drafts. A lost final acknowledgement remains
unknown and blocks another attempt. A delayed result must match the active
account grant, queue entry and attempt ID. Folder synchronization never submits mail. Startup restores future
scheduled sends and holds missed times for review.

Profile schema 16 preserves version 15 Fastmail attempts and completed
draft IDs. It distinguishes an unsent attempt from a checkpointed Gmail
request that has no assigned provider ID yet. The [coordinator](../../src/emaild/imap_sync_coordinator.cpp)
can release an interrupted attempt before the submission checkpoint offline.
After the checkpoint, a missing response requires evidence from the provider.
An already accepted message can finish syncing even after the provider has
discarded the submission record. Fastmail Sent membership alone cannot resolve an
unknown submission. The local draft, files and history are removed only after
the matching provider email and Message-ID have synced in Sent.

Run `emaild-api-mail` for an isolated D-Bus review, single-use confirmation,
simulated JMAP upload, import, submission and reconciliation. The
[adapter](../../src/emaild/api_mail_adapter.cpp) uses
[JMAP EmailSubmission/set](https://www.rfc-editor.org/rfc/rfc8621.html#section-7.5)
with an explicit delivery envelope. Recovery can repair a confirmed draft's
filing using an Email/set state precondition. Changes made elsewhere since
the read invalidate the repair.

The same test exercises the Gmail client, generated D-Bus adaptor, worker
and persistent store across restarts. The Gmail adapter rechecks the exact
[send-as identity](https://developers.google.com/workspace/gmail/api/reference/rest/v1/users.settings.sendAs)
and resolves a [reply thread](https://developers.google.com/workspace/gmail/api/guides/threads)
by the original Message-ID and matching subject within the same account.
Only the private [send request](https://developers.google.com/workspace/gmail/api/reference/rest/v1/users.messages/send)
includes a Bcc header. After an ambiguous result, recovery requires a unique
Sent match by Message-ID and sender. When Gmail has returned a message ID,
recovery uses that exact ID. A missing or conflicting match keeps the
original entry locked. A confirmed refusal permits local recovery.

Profile schema 17 preserves all earlier provider checkpoints and requires
a nonempty [immutable ID](https://learn.microsoft.com/en-us/graph/outlook-immutable-id)
before Graph submission. The [Graph adapter](../../src/emaild/graph_submission.cpp)
creates a MIME draft, uses createReply for a matching parent, checks the
server recipient groups and submits the single draft. Large attachments
use [upload sessions](https://learn.microsoft.com/en-us/graph/outlook-large-attachments)
without forwarding Graph credentials to the upload URL. A 202 response
records acceptance. Recovery requires the original immutable ID, matching
sender, a sent timestamp and a non-draft copy in Sent Items. Exchange can
assign a different Internet Message-ID. Run `emaild-api-mail` for simulated
Graph submission, attachment and recovery checks.

Profile schema 18 retains the earlier attempts and adds a durable claim
for IMAP Sent filing. The [SMTP adapter](../../src/emaild/smtp_adapter.cpp)
requires implicit TLS or mandatory STARTTLS before PLAIN or LOGIN
authentication. Refresh verifies
the outgoing login as the only concrete From address. Submission verifies
it again and sends Bcc only through the SMTP envelope. Every recipient
must be accepted before DATA. The worker records the reviewed Message-ID
after the server requests data and before writing the message.

The [IMAP adapter](../../src/emaild/camel_imap_adapter.cpp) requires one
selectable folder explicitly marked `\Sent`. It searches by Message-ID
and verifies the sender and flags. After confirmed SMTP acceptance, an
empty search can authorize one APPEND marked `\Seen` on a standard IMAP
account. The claim commits before APPEND and survives a lost reply. Only
a tagged NO or BAD or a failed write before the last byte allows another
attempt, and only after a fresh search finds no copy.
Bridge and uncertain submissions use lookup only. If a match resolves an
uncertain send, acceptance and the consumed claim commit together.
Run `emaild-smtp` and `emaild-smtp-send` for local encrypted transport and
submission recovery checks using synthetic accounts.

Run `emaild-outbound-message` to reopen synthetic MIME messages with an
independent parser. Run `emaild-delivery` to exercise the storage transitions
with a [loopback-only SMTP fixture](../../tests/emaild_delivery_test.cpp).
The fixture stops before sending any content if one recipient fails.
`emaild-storage` covers concurrent claims, failed commits, changed envelopes
and migration.

The [HTML filter](../../src/emaild/email_html.cpp) rebuilds an allowlist of
elements and fixed formatting keywords. The [mail profile](../../src/email/mail_profile.cpp)
serves one in-memory document under a private URL and blocks subresources.
The renderer uses a separate process, an off-the-record profile, a restrictive
content policy and disabled scripting. The plain alternative remains available
without WebEngine. Local message previews use the same filter and renderer.
Imported drafts use only plain text and supported local files.

The desktop entry accepts one local message file or mail link. Both peers
verify the installed executable before sharing the argument. The launcher
and receiving window each [validate the link](../../src/email/mailto_link.cpp)
before the editor receives any text. The parser accepts a bounded subset of
[RFC 6068](https://www.rfc-editor.org/rfc/rfc6068.html#section-4). It splits
fields before decoding once, preserves literal plus signs, limits each
recipient list to 4096 UTF-16 code units and the subject to 998, and rejects
unknown fields. Only To, Cc, subject and plain body reach the review dialog.
The selected account and sender come from the current profile snapshot.
The normal draft, signature, recovery and Outbox rules still apply.

The profile stores a private native message ID and a separate table of
plain text, optional filtered fragments, bounded link lists and attachment
inventories.
The inventory holds display metadata and opaque part IDs. The reader keeps
the downloaded payloads in a separate in-memory store. No received file
payloads enter the cache, mailbox signals or QML. Cache reads require an active account binding. The engine
rechecks the message source before committing a response. A foreign key
removes text when its header is deleted. Unchanged header refreshes retain
the copy. The default retention is 128 bodies per profile. Each profile can
choose 16, 64, 128, 256 or 512. Each representation is limited to 512 KiB of
UTF-8 and each private link list to 64 KiB. Clearing the cache deletes the
associated link and attachment inventories.
These copies are disposable on profile retirement.

The [API fixtures](../../tests/emaild_api_mail_test.cpp) cover label and
folder discovery, visible recipients, provider pagination, bounds and invalid
continuations. The [mailbox service tests](../../tests/emaild_mailbox_service_test.cpp)
exercise combined views, per-account alias choices and tied timestamps. The
storage suite migrates a version 6 mailbox with 2,048 equal-date headers and
pages through the result. A stable provider ID can identify one message under
several labels in a single account. IMAP UIDs are local to a mailbox. No
deduplication crosses accounts.

The 2026-09-28 source qualification used a clean configure and complete build.
On the pre-schema-correction tree, the complete 233-target run passed 232 tests;
only `calendard-manifest-schema` failed. After the identity-bound schema
correction, that test and six affected manifest, catalog and staged-install
gates passed 7/7. This supplies passing evidence across the inventory in two
runs; it is not a single post-fix 233/233 run.

The four Emaild visual targets passed at 100%, 125%, 150% and 200% scale and
wrote 160 synthetic captures: two themes, five states (`mail`, `empty`, `error`,
`preferences`, `reader`), four layouts (`wide`, `compact`, `minimum`, `rtl`),
and four scales. Empty-state tests additionally prove that every information-
banner child remains contained and vertically centered. Representative light-
and dark-mode inspection found no remaining clipping or alignment defect, and
the corrected representative view passed owner visual review. Physical keyboard,
pointer and screen-reader interaction remain manual acceptance work.

After the final source audit, a 26-test Emaild/Accounts/component/install
integration battery passed 26/26. Following visual acceptance and the banner
geometry regression, a clean complete rebuild passed, the expanded focused
integration battery passed 27/27, and the functional plus four-scale visual
battery passed 5/5. Added storage and lease regressions cover more than 64
distinct profile retirements, fail-closed binding enumeration, paused-profile
mutation rejection, and exact request binding for denial replies.

## Product and application lifecycle

| Requirement | Status | Implementation and evidence |
| --- | --- | --- |
| Emaild is an optional first-party application with a protected desktop entry, component record, launch gate and Searchd filtering. | **Implemented** | [application gate](../../src/application/first_party_application_gate.cpp), [Emaild component](../../data/components/io.github.coastlinesec.hyprshelld.emaild/manifest.json), [desktop entry](../../data/applications/hyprshelld-email.desktop.in), and `emaild-component` tests |
| The visible application and background engine are separate; the window owns presentation while the engine owns authoritative local state. | **Implemented** | [Emaild application](../../src/email), [Emaild engine](../../src/emaild), systemd unit contracts, and `email-client`/`emaild-storage` tests |
| Email1 exposes bounded snapshots, preference writes and lifecycle calls only to the accepted D-Bus authorities, rejects stale revisions and owner replacement, and never publishes credentials or provider identifiers in mailbox snapshots. | **Implemented** | [Email1 service](../../src/emaild/email_engine_service.cpp) and `emaild-authorization`, `email-client` and `emaild-storage` tests |
| Disabling a stopped engine still activates it for an exact generation-bound quiescence acknowledgement before configuration commits. | **Implemented** | [component configuration service](../../src/configd/component_config_service.cpp), [disable lifecycle fixture](../../tests/emaild_disable_lifecycle_test.cpp), and `emaild-disable-lifecycle` tests |
| Startup cannot deadlock when Config1 activates Email1 to prepare disable. Email1 registers in a bounded fail-closed bootstrap state, accepts only the current Config1 owner's lifecycle calls, then validates normal authority asynchronously. | **Implemented** | [Emaild engine startup](../../src/emaild/main.cpp), [engine service](../../src/emaild/email_engine_service.cpp), and `emaild-disable-lifecycle` tests |
| Owner loss, owner replacement, malformed acknowledgements and persistence failure fail closed without falsely reporting a completed disable. | **Implemented** | [first-party lifecycle](../../src/application/first_party_application_lifecycle.cpp), [configuration service](../../src/configd/component_config_service.cpp), and lifecycle/component tests |
| Installed artifacts include both binaries, D-Bus activation, systemd user units, desktop metadata and the component record. | **Implemented** | [data installation](../../data/CMakeLists.txt), [source targets](../../src/CMakeLists.txt), `systemd-unit-contract`, `systemd-unit-syntax` and `staged-install` tests |

## Account authority and credential boundary

| Requirement | Status | Implementation and evidence |
| --- | --- | --- |
| Existing Email grants do not silently activate Emaild. Each account requires an explicit Emaild activation and a separate background-use choice. | **Implemented** | [Online Accounts settings](../../src/settings/OnlineAccountsPage.qml), [Accounts1 contract](../../interfaces/dbus/org.hyprshelld.Accounts1.xml), and Online Accounts QML/service tests |
| Accountsd remains the authority for account identity, service connections, grants, credential generations, activation receipts and removal. | **Implemented** | [account store](../../src/accountsd/account_store.cpp), [accounts service](../../src/accountsd/accounts_service.cpp), and account store/service tests |
| Emaild receives an exact typed binding with profile, account, service, adapter, receipt, generation, resource and identity identifiers; presentation labels are not authority. | **Implemented** | [consumer bridge](../../src/accountsd/email_consumer_bridge.cpp), [engine service](../../src/emaild/email_engine_service.cpp), and bridge/service/storage tests |
| Pause first blocks new leases and profile-local mutation, then requires an exact profile/generation acknowledgement that drafts and queued work are retained. Unknown outcomes remain visible and retryable. | **Implemented** | [accounts service](../../src/accountsd/accounts_service.cpp), [Emaild storage](../../src/emaild/email_storage.cpp), and account service/storage tests |
| Removing Emaild access cannot leave a visible ghost profile or silently delete dirty drafts, queued outbox work or unknown submissions; completed-retirement replay receipts remain bounded across long-term account churn. | **Implemented** | [consumer bridge](../../src/accountsd/email_consumer_bridge.cpp), [engine retirement](../../src/emaild/email_engine_service.cpp), and removal/retention/churn tests |
| Public D-Bus, QML, configuration, registry data and Emaild durable storage contain no credential material. | **Implemented** | [lease server](../../src/accountsd/email_credential_lease_server.cpp), [lease client](../../src/emaild/email_credential_lease_client.cpp), and secret-sentinel service/storage/client tests |
| Emaild process arguments, environment and logging paths neither accept nor emit credential material. | **Implemented; source-audited** | Emaild entrypoints and error/reporting paths accept only non-secret identifiers; installed process inspection remains a manual gate. |
| Incoming and outgoing passwords and API access tokens cross only a mode-0600 private socket after a fresh challenge, bounded frame validation, exact request/receipt/generation admission, peer UID/PID/executable/unit/cgroup/invocation checks and replay rejection. Grants and denials are bound to the in-flight request. | **Implemented prototype** | [private protocol](../../src/email_credential_lease_protocol.h), [lease server](../../src/accountsd/email_credential_lease_server.cpp), [lease client](../../src/emaild/email_credential_lease_client.cpp), and synthetic credential-lease tests; root-owned installed peer evidence remains unqualified. |
| Refresh tokens leave accountsd or are substituted for a short-lived provider access token. | **Intentionally unsupported** | Accountsd refreshes and rotates credentials. The private API lease contains only the current provider access token and binding metadata. The local lease lasts at most five minutes and cannot extend provider expiry. |

## Storage and local state

| Requirement | Status | Implementation and evidence |
| --- | --- | --- |
| Emaild uses one private catalog and one private SQLite database per profile, rejects unsafe locations and isolates a corrupt profile. | **Implemented** | [Emaild storage](../../src/emaild/email_storage.cpp) and storage tests |
| Preferences use complete revisioned snapshots and stale writes cannot overwrite a concurrent save. | **Implemented** | [Email1 service](../../src/emaild/email_engine_service.cpp), [UI client](../../src/email/email_client.cpp), and client/storage tests |
| Selected text can carry bold, italic and underline through autosave, recovery, duplicate, send preparation and export. The editable copy from an external file stays plain. | **Implemented** | [Range validation](../../src/email_formatting.h), `email-drafts`, `emaild-storage`, `emaild-outbound-message`, `email-draft-message` and `email-message-import` |
| Drafts are scoped to one active profile, receipt and generation. Summary pages omit the body, Cc and Bcc. Saves and confirmed discards check the exact revision and cannot modify a queued draft. | **Implemented** | [Storage](../../src/emaild/email_storage.cpp), [Email1 methods](../../src/emaild/org.hyprshelld.Email1.xml), storage, authorization and client tests. The application and engine verify the peer's service and executable. Installed identity checks still require live qualification. |
| Catalog/profile migration, WAL recovery and restart preserve a valid last state or fail closed. | **Implemented** | [Emaild storage](../../src/emaild/email_storage.cpp) and migration/crash/recovery storage tests |
| Disable, pause and profile retirement preserve dirty drafts, queued outbox work, unknown submission outcomes and pending local mutations. | **Implemented** | [storage barriers](../../src/emaild/email_storage.cpp) and storage/lifecycle tests |
| Folder inventory, selected headers, flags and cursor commit together under the current account binding. | **Implemented** | [Storage](../../src/emaild/email_storage.cpp) and [tests](../../tests/emaild_storage_test.cpp) cover migration, restart, rollback, UID validity changes, removal and stale bindings. Header sync leaves the body cache alone. Opening a message can populate it. There is no separate full-text index. |

## Visible application

| Requirement | Status | Implementation and evidence |
| --- | --- | --- |
| Wide windows use an authored three-pane shell; compact windows use page navigation without presenting a mock inbox as real data. | **Implemented** | [Emaild view](../../src/email/EmailView.qml), QML functional tests and Emaild visual matrices |
| A new installation and a connected-but-unsynchronized profile explain the real state and provide a route to Online Accounts. | **Implemented** | [empty state](../../src/email/EmailView.qml), [UI client](../../src/email/email_client.cpp), and QML/client tests |
| The Email1 snapshot is strictly parsed and private account/connection/receipt identifiers are removed before QML presentation. | **Implemented** | [UI client](../../src/email/email_client.cpp) and `email-client` malformed/owner-replacement/sentinel cases |
| Density and reading-pane preferences save to Email1; an unsaved dialog cannot be discarded accidentally. | **Implemented** | [preferences dialog](../../src/email/EmailPreferences.qml), [UI client](../../src/email/email_client.cpp), and QML/client tests |
| Light/dark, LTR/RTL, compact/wide, minimum-size and 100/125/150/200% scale states can be constructed and captured under the generic Qt theme. | **Implemented; automated matrix and owner visual review passed** | [visual matrix](../../tests/visual/tst_email_visual.qml), QML functional geometry assertions and generated capture inspection |
| Direct composition from a mailbox, explicit account selection in a combined view, autosaving, reopening, recovery and confirmed discard work across window sizes. | **Implemented** | [Draft list](../../src/email/EmailDrafts.qml), [editor](../../src/email/EmailComposer.qml), `email-drafts`, `qml-email-basic` and the visual matrix |
| Local draft search covers subject, recipient fields and attachment names before paging. Recovery and attachment filters combine with creation or modification order. Confirmed page selections discard up to 50 exact revisions atomically. | **Implemented** | [Draft list](../../src/email/EmailDrafts.qml), [storage](../../src/emaild/email_storage.cpp), `emaild-storage`, `emaild-authorization`, `email-client`, `email-drafts` and `qml-email-basic` |
| Duplicating a draft creates independent attachment copies in its account. Export produces a local unsent MIME message with To, Cc and attachments, excludes Bcc and checks filename conflicts before writing. | **Implemented** | [Draft actions](../../src/email/EmailDraftActions.qml), [message encoding](../../src/email/draft_message.cpp), [independent reader](../../tests/email_draft_reopen.py), `email-draft-message`, `email-client`, `email-drafts`, `email-attachment-export` and `qml-email-basic` |
| Mail links require review and an explicit account-bound create action. Invalid or hidden fields, stale senders, unverified handoffs and conflicts with an editor or preview are rejected. | **Implemented** | [Review dialog](../../src/email/EmailMailtoDialog.qml), [launcher](../../src/email/application_lifecycle.cpp), `email-mailto-link`, `email-drafts`, `emaild-disable-lifecycle`, `staged-install` and `qml-email-basic` |
| Local .eml opening and drop show an account-independent formatted or plain-text preview with attachments. A confirmed import creates a separate draft under an active account, excluding sender identity and Bcc. | **Implemented** | [Message reader](../../src/email/message_import.cpp), [preview and account choice](../../src/email/EmailMessagePreview.qml), `email-message-import`, `email-drafts`, `emaild-disable-lifecycle` and `qml-email-basic` |
| To, Cc and Bcc support editable recipient chips, pasted lists, format checks and cross-field duplicate warnings. The existing text fields retain partial edits and continue to exclude Cc and Bcc from draft summaries. | **Implemented** | [Recipient field](../../src/email/EmailRecipientField.qml), [address parsing](../../src/email/EmailRecipients.js), `qml-email-recipients-basic`, `qml-email-basic` and `email-drafts` |
| Recent recipients come from confirmed local To and Cc only. Account changes, Bcc exclusion, keyboard selection, duplicate filtering, removal, clearing and opt-out are covered. | **Implemented** | [Field](../../src/email/EmailRecipientField.qml), [preferences](../../src/email/EmailRecipientPreferences.qml), `emaild-storage`, `emaild-mailbox-service`, `emaild-authorization`, `email-client`, `qml-email-recipients-basic` and `qml-email-basic` |
| Local attachments can be selected, dropped, previewed and removed. The engine saves copies atomically with draft changes, reuses retained files by ID and exposes only their count in draft lists. | **Implemented** | [Attachment controls](../../src/email/EmailAttachmentBar.qml), [local copies](../../src/email/email_attachments.cpp), [limits](../../src/email_attachment.h), draft recovery, storage, authorization, client and QML tests |
| Local, imported and downloaded attachments show warnings for recognized executable headers and filename mismatches. Single and bulk saves ask for review before choosing a destination. | **Implemented** | `email-attachment-export`, `qml-email-basic` and the [save dialog](../../src/email/EmailAttachmentSave.qml) |
| Local attachments support individual and batch saves, numbered copies and explicit overwrite decisions. The preview renders one PDF page at a time. Keyboard controls cover attachment selection, page navigation, saving, cancellation and removal. | **Implemented** | [Destination checks](../../src/email/attachment_export.cpp), [PDF rendering](../../src/email/attachment_pdf.cpp), [preview](../../src/email/EmailAttachmentViewer.qml), `email-attachment-export`, `email-attachment-pdf`, `email-drafts` and `qml-email-basic` |
| Suppress the active reader's message, update grouped notifications and offer a single-message Trash move when Archive is unavailable. | **Implemented** | [Alert tests](../../tests/emaild_notifications_test.cpp), [reader tests](../../tests/qml/tst_email.qml) |
| Per-account palette roles, local folder aliases, quiet hours, muted folders and a configurable body cache. | **Implemented** | [Storage](../../tests/emaild_storage_test.cpp), [client](../../tests/email_client_test.cpp), [window and engine](../../tests/emaild_mailbox_service_test.cpp) and [preferences](../../src/email/EmailMailboxOptions.qml) |
| Smart Mailboxes persist explicit saved local searches, refresh matches and support revision-checked edits and deletion. | **Implemented** | [Storage](../../tests/emaild_storage_test.cpp), [engine and window](../../tests/emaild_mailbox_service_test.cpp) and [interaction tests](../../tests/qml/tst_email.qml) |
| Local multi-account search supports literal text, combined filters, cached body excerpts, keyboard navigation and opt-in session history. | **Implemented** | [Storage](../../src/emaild/email_storage.cpp) applies filters before paging. [Service tests](../../tests/emaild_mailbox_service_test.cpp) exercise window-to-engine paging. [Performance tests](../../tests/emaild_search_performance_test.cpp) measure two synthetic accounts with 100,000 headers and 256 cached bodies. [View tests](../../tests/qml/tst_email.qml) cover highlights, folder filtering and history. |
| Opt-in per-account notifications group new unread mail, limit preview content, honor lock privacy and offer one-use Open, Mark read and Archive actions. | **Implemented** | [Synthetic scheduled mail](../../tests/emaild_notifications_test.cpp), [service and lock policy](../../tests/notification_dbus_test.cpp), [presentation](../../tests/qml/tst_notification_center.qml) and [coordinator](../../tests/emaild_sync_coordinator_test.cpp) tests. |
| Per-account background checks require a current grant and an explicit schedule. One account checks at a time. Power, sleep and network changes can suspend a check. | **Implemented** | [Scheduling and recovery](../../tests/emaild_background_sync_test.cpp), [system conditions](../../tests/emaild_sync_conditions_test.cpp), [login activation](../../tests/emaild_disable_lifecycle_test.cpp) and [Preferences](../../tests/qml/tst_email.qml) cover isolated services and synthetic accounts. |
| Inbox arrival detection establishes a silent baseline, ignores backfill and suppresses repeated messages. | **Implemented** | [Storage tests](../../tests/emaild_storage_test.cpp) cover upgrade, restart, cancellation, alias copies, UID validity and API paging. [Coordinator tests](../../tests/emaild_sync_coordinator_test.cpp) verify that automatic checks do not request outgoing credentials. |
| Manual folder refresh, per-account pages, All Inboxes with optional alias folders, All Sent, All Trash and All Junk. | **Implemented** | [Email1](../../src/emaild/org.hyprshelld.Email1.xml) restricts mailbox access to the verified window. [Client](../../src/email/email_client.cpp) and [view](../../src/email/EmailView.qml) keep local drafts separate from server folders. |
| Explicit message reads preserve server flags, use a private bounded cache and ignore stale replies. | **Implemented** | [Email1](../../src/emaild/email_engine_service.cpp), [storage](../../src/emaild/email_storage.cpp), `emaild-mailbox-service`, `emaild-storage`, `emaild-imap-sync`, `emaild-api-mail` and `qml-email-basic` |
| Review selected message web addresses and show mismatch warnings. Browser handoff requires explicit confirmation of a validated HTTPS destination. | **Implemented** | `emaild-html`, `emaild-storage`, `emaild-mailbox-service`, `email-client` and `qml-email-basic` with a synthetic URL handler |
| Filtered HTML, isolated rendering, style changes and plain-text fallback. | **Implemented** | `emaild-html`, `email-renderer`, `email-message-import` and `qml-email-basic` |
| Download received files on demand, cancel and retry, preview and save one or all with conflict handling. | **Implemented** | [Received files](../../src/email/EmailReceivedAttachments.qml), [part metadata](../../src/received_part.h), `emaild-mailbox-service`, `email-client`, `emaild-imap-sync`, `emaild-api-mail` and `qml-email-basic` |
| Reply, Reply All and Forward create local drafts, suppress recognized self addresses and duplicates, exclude incoming Bcc and optionally copy selected files on forward. | **Implemented** | [Draft construction](../../src/email/reply_message.cpp), [account and file selection](../../src/email/EmailReplyDialog.qml), `email-reply-message`, `email-client`, `emaild-imap-sync`, `emaild-storage` and `qml-email-basic` |
| Gmail, Microsoft Graph and Fastmail JMAP identity discovery, per-account defaults, reply selection, self filtering and sender recovery. | **Implemented** | [Adapter fixtures](../../tests/emaild_api_mail_test.cpp), [client](../../tests/email_client_test.cpp), [storage](../../tests/emaild_storage_test.cpp), [editor](../../tests/email_drafts_test.cpp) and [service admission](../../tests/emaild_authorization_test.cpp) |
| Local review checks a saved draft, its sender, all recipient fields and stored files. The Outbox protects the reviewed revision, rejects duplicate moves, rechecks in place and returns the same draft on cancellation. | **Implemented** | [Review](../../src/email/EmailSendReview.qml), [Outbox](../../src/email/EmailOutbox.qml), [storage](../../src/emaild/email_storage.cpp), `emaild-storage`, `emaild-authorization`, `email-client`, `email-drafts`, `email-reply-message`, `qml-email-basic` and the visual matrix |
| Prepare MIME for verified senders, preserve attachment bytes and thread headers, and keep Bcc in the private envelope. | **Implemented** | [Encoder](../../src/emaild/outbound_message.cpp), [independent parser](../../tests/emaild_outbound_reopen.py) and [storage](../../src/emaild/email_storage.cpp) |
| Enforce an exclusive attempt and handle transport failures without replaying a possible acceptance. | **Implemented** | [Loopback simulation](../../tests/emaild_delivery_test.cpp) and [storage tests](../../tests/emaild_storage_test.cpp). |
| Per-account templates store reusable subject and plain text locally. Preview and revision-checked edits, confirmed deletion, copying from drafts and composing with the current sender keep recipients and attachments separate. | **Implemented** | [Template library](../../src/email/EmailTemplates.qml), [storage](../../src/emaild/email_storage.cpp), `emaild-storage`, `emaild-authorization`, `email-client`, `email-drafts`, `qml-email-basic` and the visual matrix |
| Review detects English attachment phrases locally, skips signatures and quotes, and offers file selection, one-time dismissal or a preference to disable reminders. | **Implemented** | [Detector](../../src/email/EmailAttachmentReminder.js), [review](../../src/email/EmailSendReview.qml), `qml-email-attachment-reminder-basic`, `qml-email-basic`, `email-drafts`, `email-client`, `emaild-storage`, `emaild-authorization` and the visual matrix |
| Snooze received Inbox messages, review and adjust their return times in Snoozed, return early, recover after restart and group private reminders. | **Implemented** locally | [Snooze dialog](../../src/email/EmailSnoozeDialog.qml), `emaild-storage`, `emaild-mailbox-service`, `emaild-notifications`, `email-client`, `email-drafts`, `qml-email-basic` and the visual matrix |
| Schedule reviewed mail in a named time zone, change or cancel it in the Outbox and recover future sends on restart. Missed times require review. | **Implemented** for local background delivery | [Schedule editor](../../src/email/EmailScheduleEditor.qml), [engine](../../src/emaild/email_engine_service.cpp), `email-client`, `email-drafts`, `emaild-storage`, `emaild-authorization`, `emaild-api-mail`, `emaild-smtp-send`, `qml-email-basic` and the visual matrix |
| Undo Send holds a confirmed message locally, shows remaining time, cancels back to drafts and stops on interruption. The delay is configurable across accounts and can be disabled. | **Implemented** | [Outbox](../../src/email/EmailOutbox.qml), [client](../../src/email/email_client.cpp), [preferences](../../src/email/EmailPreferences.qml), `email-client`, `email-drafts`, `emaild-storage`, `emaild-authorization`, `qml-email-basic` and the visual matrix |
| Send one confirmed message through Gmail API, Microsoft Graph or Fastmail JMAP, recheck senders, report the submission status and sync Sent. | **Implemented prototype** | [Outbox](../../src/email/EmailOutbox.qml), [service](../../src/emaild/email_engine_service.cpp), [API mail tests](../../tests/emaild_api_mail_test.cpp), `emaild-authorization`, `emaild-storage`, `email-client` and `qml-email-basic`. Real provider qualification remains separate. |
| Send one confirmed message using the authenticated SMTP login and reconcile Sent through IMAP or Proton Mail Bridge. | **Implemented prototype** | [SMTP](../../src/emaild/smtp_adapter.cpp), [coordinator](../../src/emaild/imap_sync_coordinator.cpp), `emaild-smtp`, `emaild-smtp-send` and `emaild-storage`. Live provider and Bridge checks remain pending. |
| Mark selected messages read, unread, starred or unstarred. Recover partial results without toggling confirmed items. | **Implemented prototype** | [API tests](../../tests/emaild_api_mail_test.cpp), [IMAP tests](../../tests/emaild_imap_sync_test.cpp), `emaild-mailbox-service`, `emaild-sync-coordinator`, `email-client`, `qml-email-basic` and the visual matrix. Live provider and shared mailbox checks remain pending. |
| Archive, file, trash, restore to Inbox and undo the last move, including combined selection and partial authorization. | **Implemented prototype** | [Folder picker](../../src/email/EmailOrganization.qml), [private admission and cache](../../tests/emaild_mailbox_service_test.cpp), `emaild-sync-coordinator`, `emaild-api-mail`, `emaild-imap-sync`, `email-client`, `qml-email-basic` and visual coverage. Live provider and desktop checks remain open. |
| Report junk and restore to Inbox, including mixed selections, withdrawn previews and interrupted requests. | **Implemented prototype** | [Client](../../tests/email_client_test.cpp), [API adapters](../../tests/emaild_api_mail_test.cpp), [IMAP](../../tests/emaild_imap_sync_test.cpp), [notifications](../../tests/emaild_notifications_test.cpp) and [storage](../../tests/emaild_storage_test.cpp) use synthetic mail. Live provider behavior remains to be checked. |
| Per-account conversation view, related Sent messages, cached previews, keyboard expansion and explicit selection. | **Implemented prototype** | [Storage](../../tests/emaild_storage_test.cpp) checks native IDs, ambiguous references, cycles, migration and limits. [Service](../../tests/emaild_mailbox_service_test.cpp) checks real folder routing and cursors. [List](../../tests/qml/tst_email.qml) covers shortcuts, selection and settings. [Performance](../../tests/emaild_search_performance_test.cpp) measures lookup across two 50,000-message accounts. |
| Review an iCalendar attachment and open its date in Calendard after an explicit request. | **Implemented** | [Parser and tests](../../tests/attachment_calendar_test.cpp), [attachment preview](../../src/email/EmailAttachmentViewer.qml), [Calendard activation](../../tests/calendard_activation_test.cpp). No import or RSVP. |
| Remote content, general draft synchronization, provider-side search and invitation mutation or RSVP. | **Deferred** | The reader blocks remote resources and scripts. |

## Adapter operation matrix

The tests exercise these source capabilities with synthetic accounts. Provider operations
remain **implemented prototypes** until live qualification. **Local** means Emaild
owns the operation on this device. **Deferred** means there is no working control
for it. Every connection requires explicit activation in Online Accounts. The
three browser-based providers also require a configured OAuth client.

| Operation | IMAP and SMTP | Proton Mail Bridge | Gmail API | Microsoft Graph | Fastmail JMAP |
| --- | --- | --- | --- | --- | --- |
| Credential gate | Incoming and outgoing passwords over TLS | Local Bridge credentials and pinned loopback TLS | Gmail modify access | Mail.ReadWrite and Mail.Send, plus User.Read for the sender | Personal account with Core, Mail and Submission |
| Discover folders | Selectable folders and special-use roles | Bridge IMAP folders | Labels and derived Archive view | Well-known and nested folders | Mailbox/get with mailbox rights |
| Refresh and load older | UID window and UIDVALIDITY | Same IMAP bounds | Page tokens | Checked next links | Email/query pages |
| Read without marking read | BODY.PEEK | BODY.PEEK | Bounded MIME parts | HTML or text projection | Checked bodyValues |
| Conversations | Message-ID ancestry | Message-ID ancestry | threadId | conversationId | threadId |
| Download selected file | One MIME section | One MIME section | Embedded data or current attachment ID | File attachments only | Blob/get or authorized same-host download |
| Read state and stars | Writable folder and permanent flag | Same IMAP checks | UNREAD and STARRED | isRead and flag | Conditional keyword change with rights |
| Archive, move, trash and restore | MOVE and UIDPLUS required | Same IMAP checks | Label changes | Move with immutable ID | Conditional mailbox changes |
| Junk and restore | Move only | Move only | SPAM and INBOX | reportMessage with move | Junk keywords and mailbox changes |
| Verified From | Outgoing login address | Bridge login address | Primary and accepted send-as aliases | Primary mailbox only | Concrete Identity/get addresses |
| Submit after confirmation | SMTP after all recipients accepted | All recipients required | messages.send | Send verified server draft | Email/import and EmailSubmission/set |
| Blind recipients | Envelope only | Envelope only | Private upload header | Private draft recipients | Submission envelope only |
| Reconcile Sent | Sender and Message-ID, guarded APPEND after acceptance | Lookup only, Proton files Sent | Exact ID or unique verified Sent match | Immutable ID and non-draft Sent copy | Exact email and submission evidence |
| Unified Inbox, Sent, Trash and Junk | Local | Local | Local | Local | Local |
| Account colors, folder aliases, included folders and mutes | Local | Local | Local | Local | Local |
| Read cached text, clear copies or set retention | Local | Local | Local | Local | Local |
| Preview images, PDFs, calendar files and web links | Local | Local | Local | Local | Local |
| Reply, Reply All, Forward and choose files | Local | Local | Local | Local | Local |
| Open, import and export .eml files | Local | Local | Local | Local | Local |
| Signatures, spelling and recipient history | Local | Local | Local | Local | Local |
| Search, Smart Mailboxes and Snooze | Local | Local | Local | Local | Local |
| Compose, format, use templates, duplicate and autosave | Local | Local | Local | Local | Local |
| Undo Send and Send Later | Local | Local | Local | Local | Local |
| Scheduled checks and new mail alerts | Opt-in polling | Requires running Bridge | Opt-in polling | Opt-in polling | Opt-in polling |
| Provider search, draft mirroring, push sync and queued offline edits | Deferred | Deferred | Deferred | Deferred | Deferred |

Across all adapters the reader supports filtered HTML with a plain-text fallback,
on-demand attachment previews and saving, web link review and a single-event
calendar preview when the provider supplies the file. Opening the day in
Calendard transfers only the date. Remote images, event mutation, RSVP and
permanent deletion have no controls. A provider draft created during submission
serves only that submission. New mail checks use scheduled polling. Local
search scans synchronized headers and selected cached text. No provider
receives the search terms. Offline reading and draft editing work locally.
Changes to provider folders or flags require a connection and confirmation
of the affected messages. There is no automatic replay of failed edits.

Send Later and Undo Send hold the message on this machine until submission.
Permitted background execution, account readiness and the machine's clock
determine whether a scheduled attempt can run. A transport acknowledgement
does not establish delivery to a recipient. An interrupted attempt requires
reconciliation before another send. No adapter offers recall after acceptance.

Explicit remote image loading, inline image composition, provider rules,
Outlook categories and Focused Inbox, Searchd content indexing, and
cryptographic signing and encryption are outside this operation set.
Contact suggestions use per-account local history until a Contacts consumer
is available. A calendar file opens a date only. No calendar account access
is implied by an email grant.

The [mailbox tests](../../tests/emaild_mailbox_service_test.cpp),
[IMAP fixtures](../../tests/emaild_imap_sync_test.cpp),
[SMTP submission tests](../../tests/emaild_smtp_send_test.cpp) and
[API fixtures](../../tests/emaild_api_mail_test.cpp) cover the shared operations
and provider differences. See the [Emaild manual](../../docs/emaild.md) for
permissions, scheduling, file limits and recovery steps.

For explicit flag changes, Gmail modifies only UNREAD or STARRED. Microsoft
Graph patches isRead or flag in groups of at most 20. JMAP checks the rights
of all owning mailboxes and applies a conditional keyword patch. IMAP and
Proton Mail Bridge require READ-WRITE and the requested permanent flag.
Requalify the IMAPX command and status layout on Camel upgrades using the
encrypted loopback tests, including read-only selection and denied STORE.

For moves, Gmail adds and removes specific labels. Its Archive view excludes
Inbox, Sent, Drafts, Spam and Trash. Graph requests immutable IDs and checks
the destination of each individual move. JMAP checks removal and addition
rights and uses the current Email state. IMAP requires MOVE and UIDPLUS.
An exact COPYUID mapping, either tagged or untagged, supplies the new UIDs
and destination validity. No copy, delete or expunge fallback is permitted.
The encrypted loopback test follows archive, undo, refusal and cache reopen
through the real client and engine. It also exercises the Camel command and
status layouts used to read COPYUID.

For junk classification, Gmail changes SPAM and INBOX together. Graph
checks source membership before requesting [reportMessage](https://learn.microsoft.com/en-us/graph/api/message-reportmessage?view=graph-rest-1.0)
with a move. Confirmation requires the same immutable ID in the expected
folder. Fastmail JMAP checks keyword and filing rights and updates
`$junk` and `$notjunk` with mailbox membership in a conditional write.
IMAP and Bridge use the verified MOVE path without a separate spam report.
Classification has no general undo receipt or automatic retry.

Gmail can include inline MIME data in a message response. Only an unnamed
inline body can trigger an additional part request during reading. Graph
requests HTML and can retry with a text projection for an invalid or oversized
response. Fastmail checks mailbox membership and rejects truncated text.
IMAP validates UIDVALIDITY, UID and section. The reader caps each encoded
body part at 2 MiB and skips named files when selecting the body.

Each file request resolves the current provider inventory again and checks
the source before delivery. IMAP uses BODY.PEEK for one section with wire
limits of 14 MiB for base64 and 32 MiB for quoted-printable. Gmail resolves
the selected part's current locator or decodes its embedded value. Graph
requests metadata and retrieves file attachments via $value. Inline files
are excluded except for an advertised text/calendar attachment.
Fastmail uses Blob/get when available or an exact api.fastmail.com download
template. A lease cannot follow a redirect or switch to a file host. The
reader accepts ten listed files, 10 MiB decoded per file and 25 MiB of
completed copies per message. The save and preview controls share the local
draft file limits and destination checks.

A successful manual API refresh replaces the selected folder's cached header
pages. Scheduled checks preserve older pages. Load older appends to the sequence. IMAP refreshes reconcile a bounded UID
window and track the oldest scanned UID separately. No adapter subscribes to
server changes. An IMAP rename without stable identity can appear as a new
folder. The user may need to include it again. Fastmail sessions must use the
supported API host.

## Acceptance boundary

Synthetic tests use temporary storage, private D-Bus sessions, reserved example
identities and controlled fake secrets. They exercise local TLS and protocol
behavior. Provider interoperability, a real Secret Service session and
installed-system peer evidence require separate qualification.

Live scheduling checks still need a real session startup, sleep and wake,
a change between metered and unmetered networks, battery and charger
transitions, a locked keyring, and mail delivered to an included alias folder.
Verify that no old messages appear new after the first check and that a paused
account requests no further credentials.

Foundation-level manual acceptance still covers physical interaction and
accessibility review; installed desktop/Searchd/component activation; real
systemd-user lifecycle behavior; root-owned installed peer-evidence validation
for the private lease with a safe synthetic credential when separately
authorized; and a real Secret Service/keyring round trip when separately
authorized.

Authorized live acceptance of mailbox/provider operations begins only after an
adapter implements the claimed operation. It must separately cover sign-in/MFA,
keyring lock and rotation, provider revocation, initial and incremental
synchronization, offline changes, multi-account isolation, send outcome
certainty, pause/removal races and cleanup. A successful foundation test is not
evidence that Emaild has read or sent mail.
