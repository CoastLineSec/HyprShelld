# Online Accounts requirement coverage

This record freezes the Online Accounts foundation contract through
service-model version 6. It separates a connection that HyprShelld can safely
retain and recheck from Calendar and Emaild consumer handoffs, and separates
those handoffs from claims that messages or files have been read. The original
provider-connection baseline entered Slice 6 at `b65701d`; the current contract
adds the version-11 Emaild binding, lifecycle and credential-lease boundary.

A row marked **Implemented** has source and focused automated evidence. A row
marked **Experimental** is implemented behind an explicit warning but depends
on a community integration that is not a stable public provider API. A row
marked **Deferred** has no enabled product path. **Pending authorized live
check** means synthetic qualification exists but no provider account,
registration, or production credential was used for this record.

## Qualification baseline

| Item | Accepted contract | Local Slice 6 environment |
| --- | --- | --- |
| Account registry | Version 11; versions 1–10 migrate through the validated loader; unsupported future versions fail closed | `account-store` and `accounts-service` focused tests |
| Public projection | `org.hyprshelld.Accounts1`, service-model versions 1–6 | `accounts-client`, `accounts-dbus`, and QML parser tests |
| Qt | 6.8 or newer | 6.11.2 |
| Secret Service client | libsecret 0.21 or newer | 0.21.7 |
| TLS and token crypto | OpenSSL 3.0 or newer; bundled jwt-cpp 0.7.2 | OpenSSL 3.6.4; jwt-cpp 0.7.2 |
| Mail protocols | Evolution Data Server Camel 3.50 or newer | 3.60.2 |
| Connected CalDAV consumer | Evolution Data Server 3.50 or newer with the qualified HyprShelld credential-module contract; libical 4.0 or newer | EDS/libecal 3.60.2; opt-in connected tests passed against the qualified private build |
| Proton Mail companion | `/usr/lib/protonmail/bridge/bridge`, final versions from 3.26.0 to below 4.0.0 | Controlled executable fixture only |
| Proton Drive companion | trusted `proton-drive`, version 0.8.0 | Controlled executable fixture only |
| Experimental iCloud Drive adapter | trusted `/usr/bin/rclone`, exactly version 1.75.1 | Controlled executable fixture only |

Package version ranges are compatibility promises, not claims that every
version in each range was exercised here. Real GNOME Keyring persistence is an
opt-in fixture and must be reported separately from an ordinary
`credential-vault` pass.

## Final Slice 6 automated verification

The following checks were run against the completed source tree on
2026-09-28. They are synthetic/local qualification, not live-provider evidence.

| Gate | Result |
| --- | --- |
| Debug configure and complete build | **Passed** |
| All 220 default CTest registrations | **Passing evidence for every test.** The broad concurrent sweep passed 218 immediately; `wallpaper-image` passed on its immediate isolated rerun, and `qml-modules` exposed one stale test assumption after the provider projection was corrected. That assertion was corrected and the complete QML aggregate then passed all 1,228 cases. |
| Changed Online Accounts backend, client, handoff, D-Bus, provider, mail, QML, coverage, package, manual-install and staged-install gates | **Passed** after the final changes; `mail-probe` also passed five consecutive focused runs. |
| Online Accounts visual matrices | **Passed** with the Basic/generic control style at scale 1 and 1.25, including compact/wide, LTR/RTL, light/dark, dependency-missing and experimental states. Representative dark/RTL, light dialog and blocked-state captures were also inspected. |
| Qualified private EDS account lifecycle | **Passed:** 5 cases passed and the separate stock-backend negative case was intentionally skipped in the qualified run. |
| Qualified private EDS Calendard data path | **Passed:** 4 cases, including recurrence round-trip, source selection and offline retention. |
| Whitespace/diff, Python fixture parse and QML lint | **Passed**; existing informational QML lint output remains non-failing. |

No live provider account, real provider registration, real GNOME Keyring
persistence, real Proton/rclone companion session, host package installation,
screen reader or physical-pointer session was used for this record.

## Shared authority and lifecycle contract

| Requirement | Status | Implementation and automated evidence |
| --- | --- | --- |
| One account authority owns normalized accounts, grants, service connections, consumer bindings, and cleanup records. | **Implemented** | [account store](../../src/accountsd/account_store.h), [store validation](../../src/accountsd/account_store.cpp), [service](../../src/accountsd/accounts_service.cpp), [store tests](../../tests/account_store_test.cpp), and [service tests](../../tests/accounts_service_test.cpp) |
| HyprShelld-owned credentials are stored only in Secret Service with typed provider, role, audience, account, service, and generation metadata. Companion-owned sessions remain in their companion's credential store. The JSON registry and Accounts1 projection remain secret-free. | **Implemented** | [credential vault](../../src/accountsd/credential_vault.cpp), [vault tests](../../tests/credential_vault_test.cpp), secret-sentinel cases in [service tests](../../tests/accounts_service_test.cpp), and [D-Bus tests](../../tests/accounts_dbus_test.cpp) |
| Replacement is validated and staged before the active connection changes. A failed check or credential rotation retains the last complete local graph. | **Implemented** | Transaction, crash, fsync, rotation, cancellation, and stale-generation cases in [store tests](../../tests/account_store_test.cpp) and [service tests](../../tests/accounts_service_test.cpp) |
| Provider, issuer, tenant, subject, callback state, audience, scope, endpoint, and credential-envelope mismatches fail before publication. | **Implemented** | [Nextcloud tests](../../tests/accounts_provider_test.cpp), [Google tests](../../tests/google_provider_test.cpp), [Microsoft tests](../../tests/microsoft_provider_test.cpp), [Fastmail tests](../../tests/fastmail_provider_test.cpp), [Dropbox tests](../../tests/dropbox_provider_test.cpp), and service-level foreign-envelope cases |
| Uncommitted requests are caller-owned, bounded, cancellable, and invalidated when the D-Bus owner disappears. Late replies cannot publish. Once removal is durably committed, it continues independently so cleanup cannot be abandoned with half-removed state. | **Implemented** | [Accounts1 contract](../../interfaces/dbus/org.hyprshelld.Accounts1.xml), [D-Bus tests](../../tests/accounts_dbus_test.cpp), and cancellation/generation cases in every provider suite |
| A registered provider's HTTP 429, including a `Retry-After` header, ends the bounded operation as `server-unavailable` after one request. HyprShelld does not automatically replay an authorization or rotating-token operation; the user starts a new Check or reconnect after the provider's wait. | **Implemented no-auto-replay policy** | Rate-limit cases in the Google, Microsoft, Fastmail, and Dropbox provider suites assert one request, no accepted result, and no delayed retry |
| Calendar sharing is separately consented and receipt-qualified. Pausing or removal never claims completion while the EDS consumer outcome is unknown. | **Implemented** | [calendar integration tests](../../tests/accounts_calendar_test.cpp), [EDS module tests](../../tests/accounts_eds_module_test.cpp), and pause/removal cases in [service tests](../../tests/accounts_service_test.cpp) |
| Emaild access is a distinct versioned, receipt-qualified binding and is off by default for every pre-existing Email connection. Account authorization, Emaild lifecycle and background permission remain separate. | **Implemented** | [account store](../../src/accountsd/account_store.cpp), [Accounts service](../../src/accountsd/accounts_service.cpp), [Email bridge](../../src/accountsd/email_consumer_bridge.cpp), [store tests](../../tests/account_store_test.cpp), [service tests](../../tests/accounts_service_test.cpp), and [client tests](../../tests/accounts_client_test.cpp) |
| Emaild pause/removal first stops leases, then requires exact quiescence and retirement acknowledgements. Unknown outcomes remain non-leasing and retryable; profiles with protected work are hidden as `off-retained`, never silently deleted. | **Implemented** | Two-phase, owner-loss, replay, retained-work and empty-removal cases in [service tests](../../tests/accounts_service_test.cpp), [bridge activation tests](../../tests/email_consumer_bridge_activation_test.cpp), and [Emaild storage tests](../../tests/emaild_storage_test.cpp) |
| Emaild's credential lease is private, bounded, mutually peer-authenticated, generation-bound and zeroized. Public D-Bus, QML and durable account configuration remain secret-free. | **Implemented** | [lease server](../../src/accountsd/email_credential_lease_server.cpp), [lease client](../../src/emaild/email_credential_lease_client.cpp), and wrong-UID/PID/unit/executable/receipt/generation/challenge/size/replay/race cases in [lease tests](../../tests/email_credential_lease_test.cpp) |
| Manual IMAP, Bridge, Gmail API, Graph Mail and Fastmail JMAP refreshes load folder inventory and bounded headers. Opening a message retrieves the body and attachment list. Explicit file requests use the same account binding. Local replies and forwards use the selected active draft account. Gmail, Microsoft Graph and Fastmail JMAP expose sending identities through a private lookup using the mail grant. For IMAP and Bridge, Emaild verifies the outgoing email address over TLS on refresh. All require an explicitly confirmed Outbox submission. Remote content stays blocked. Files remains connection metadata only. | **Implemented** | [API mail fixtures](../../tests/emaild_api_mail_test.cpp), [IMAP qualification](../../tests/emaild_imap_sync_test.cpp), [mailbox admission](../../tests/emaild_mailbox_service_test.cpp), [sync coordinator](../../tests/emaild_sync_coordinator_test.cpp), `emaild-smtp` and `emaild-smtp-send`. Files continues to publish `consumerEnabled=false`, `consumerState=off`, and `syncHealth=not-running` in [service tests](../../tests/accounts_service_test.cpp) and [client tests](../../tests/accounts_client_test.cpp) |
| Background access permits scheduled checks only after the user chooses a nonzero interval in Emaild. | **Implemented** | [Emaild service tests](../../tests/emaild_background_sync_test.cpp) cover independent intervals, network and power policy, recovery and closed-window checks. [Storage tests](../../tests/emaild_storage_test.cpp) cover reset on loss of access. |
| Search in Emaild uses only synchronized mail in active profiles, with optional session history. No new provider scope or credential lease is needed. | **Implemented** | [Window and engine tests](../../tests/emaild_mailbox_service_test.cpp) check active bindings, result pages and scoped folder discovery. [Client tests](../../tests/email_client_test.cpp) cover authority loss and history removal. |
| Saving an account never enables Searchd cloud indexing or bulk download. | **Implemented negative contract** | No account-to-Search1 data path exists; user-facing boundary is documented in [Online Accounts](../../docs/online-accounts.md) |

## Connector records

Each record includes the required dependency, operations, credential owner and
type, endpoint trust, identity and authorization boundary, renewal/reconnect,
pause/removal semantics, automated evidence, live evidence, and known limits.

### Nextcloud account, Calendar, and Files

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Nextcloud Login Flow v2 and OCS identity over Qt Network; CalDAV and WebDAV adapters; qualified EDS consumer only after explicit calendar sharing |
| Operations | Account identity check; bounded CalDAV principal/home/direct-calendar discovery; WebDAV `OPTIONS` and depth-zero `PROPFIND` |
| Credential owner / type | HyprShelld Secret Service item containing the Nextcloud application password. Calendar and Files reuse the exact primary grant. |
| Endpoint trust | Canonical HTTPS instance, normal PKI, no cross-origin login return, and DAV redirects restricted to the accepted origin and path boundary |
| Identity / authorization | Stable OCS account identity plus exact instance. The application password can be broader than the bounded operations HyprShelld performs. No mailbox is inferred. |
| Renewal / reconnect | No refresh token. Reconnect repeats Login Flow and must preserve the accepted identity. |
| Pause / removal | Calendar sharing has acknowledged pause semantics. Files disconnect preserves the account identity and unrelated Calendar/Email state. Local removal does not claim remote revocation. |
| Automated evidence | `accounts-provider`, `caldav-provider`, `webdav-provider`, and Nextcloud lifecycle cases in `accounts-service` |
| Live evidence | **Pending authorized live check** — no disposable Nextcloud instance/account was used. |
| Limits | No mail-server inference; no event read before sharing; no file listing, transfer, mount, offline sync, or indexing |

### CalDAV application-password connections

This shared adapter covers iCloud, Yahoo, Fastmail, explicit Custom/CalDAV, and
an attached Nextcloud Calendar grant.

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | CalDAV discovery through Qt Network; qualified EDS credential module for consumer sharing |
| Operations | Bounded current-principal, calendar-home, and direct collection metadata discovery; no event body is read |
| Credential owner / type | HyprShelld Secret Service application-password item bound to the exact provider/root authority |
| Endpoint trust | Normal PKI; fixed bootstrap origins for iCloud, Yahoo, and Fastmail; iCloud pool allowlist; explicit custom HTTPS origin; at most five bounded redirects |
| Identity / authorization | Authenticated CalDAV principal. A login label is not treated as an OIDC or browser-account identity. Empty calendar homes are valid but cannot claim qualified sharing. |
| Renewal / reconnect | No refresh. Reconnect must return the same principal before replacement. |
| Pause / removal | Sharing is off by default and uses EDS receipt-qualified pause/removal. A CalDAV-only connection is removed as a complete account rather than service-disconnected. |
| Automated evidence | `caldav-provider`, Calendar graph/lifecycle cases in `accounts-service`, `accounts-calendar-isolated` when configured, and `accounts-eds-module` |
| Live evidence | **Pending authorized live check** for every provider. |
| Limits | Synthetic Qt replies do not prove a public provider TLS deployment; invitations and general event synchronization are outside the connection probe |

### IMAP and SMTP password connections

This shared adapter covers fixed iCloud, Yahoo, Fastmail, and mailbox.org
endpoints plus explicit Nextcloud, Synology, and Custom endpoints.

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | EDS Camel; IMAP and SMTP using implicit TLS or mandatory STARTTLS only |
| Operations | The connection probe makes at most one authentication attempt per configured endpoint, and exactly one when transport negotiation reaches authentication. SMTP performs no mail operation. Camel IMAP may perform bounded capability, namespace, subscription, and `INBOX` metadata checks while connecting; the qualified fixture rejects every message-content command, including `FETCH` and `UID`, and permits no send operation. |
| Credential owner / type | HyprShelld Secret Service password, typed by incoming/outgoing role and transport-qualified authority |
| Endpoint trust | Normal PKI for remote hosts; no insecure fallback. The only self-signed exception is an exact SHA-256 pin on numeric IPv4 loopback for Proton Mail Bridge. |
| Identity / authorization | Incoming login is the local account label. Emaild can send only as an authenticated outgoing login that is a full email address. Attaching a standards service to another account is explicit user grouping, not cross-service provider proof. |
| Renewal / reconnect | No refresh. Both replacement endpoints must validate before the old connection changes. |
| Pause / removal | Emaild access is off by default. When enabled, pause/removal uses the exact receipt and a two-phase quiescence barrier. Empty profiles can be removed; protected local work becomes `off-retained` and blocks Email disconnect until safely resolved. |
| Automated evidence | `mail-probe`, provider-preset cases, and mail transaction/lifecycle cases in `accounts-service`; the fail-closed production Camel fixture covers IMAP implicit TLS, IMAP STARTTLS, SMTP implicit TLS, and SMTP STARTTLS, asserts exactly one authentication attempt on successful/auth-rejected probes and none before transport qualification, bounds every accepted command, exposes a non-empty `INBOX`, and rejects content access |
| Live evidence | **Pending authorized live check** for all listed providers and Bridge. |
| Limits | Connection does not certify message download, folder behavior, sending, delivery, quotas, or Emaild cache behavior |

### WebDAV Files password connections

This shared adapter covers Nextcloud, Fastmail, mailbox.org, explicit Synology,
and Custom/WebDAV roots.

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | HTTPS WebDAV through Qt Network |
| Operations | `OPTIONS` plus depth-zero `PROPFIND`; retains bounded root name, DAV classes, methods, and lossless decimal quota values |
| Credential owner / type | HyprShelld Secret Service Basic credential bound to the exact canonical root; Nextcloud reuses its primary application password |
| Endpoint trust | Normal PKI; redirects must remain on the accepted origin and beneath the root path |
| Identity / authorization | Exact login/root. Attachment to another provider record is user grouping, not cryptographic identity proof. |
| Renewal / reconnect | No refresh. Replacement is checked before commit. |
| Pause / removal | No Files consumer or pause state. Disconnect is service-scoped unless it leaves an otherwise empty standards-only account. |
| Automated evidence | `webdav-provider` and WebDAV/Nextcloud lifecycle cases in `accounts-service` |
| Live evidence | **Pending authorized live check** for all listed providers. |
| Limits | No child listing, content access, sharing, mount, transfer, offline copy, conflict handling, or indexing |

### Google identity and Calendar, Gmail, and Drive grants

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Project-owned Google Desktop OAuth registration; OIDC; Calendar API v3, Gmail API v1, and Drive API v3; OpenSSL and jwt-cpp 0.7.2 |
| Operations | Connection checks cover UserInfo and a bounded calendar list, Gmail profile or Drive quota. Emaild can separately request labels and message metadata. |
| Credential owner / type | HyprShelld Secret Service refresh token plus DPoP private key/nonces |
| Endpoint trust | Fixed HTTPS endpoints, manual redirect policy, ephemeral IPv4 loopback callback, exact state/nonce/issuer/audience/JWKS checks |
| Identity / scopes | Stable OIDC subject. Identity is exactly `openid email`; a service grant adds exactly Calendar, `gmail.modify`, or Drive scope. |
| Renewal / reconnect | Refresh and token rotation are staged; reconnect and added services must return the same subject/issuer. |
| Pause / removal | Enabled Emaild profiles use private Gmail access-token leases for manual refresh, opt-in scheduled inbox checks and on-demand reading. Any enabled profile must pass the same two-phase pause/retirement barrier before the Email grant can disconnect. Files has no consumer; provider Calendar currently publishes no EDS source. |
| Automated evidence | `google-crypto`, `google-callback`, `google-provider`, and registered-service transaction cases in `accounts-service` |
| Live evidence | **Pending authorized live check** — no registration, consent review, account, MFA, or refresh cycle was exercised. |
| Limits | No event or file consumer. Emaild requests one page of message IDs at a time and loads text for individually opened messages. |

### Microsoft identity and Graph Calendar, Mail, and Files grants

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Project-owned Entra native registration; OAuth/OIDC and Microsoft Graph v1.0; OpenSSL and jwt-cpp 0.7.2 |
| Operations | OIDC identity plus one bounded Calendar, Mail, or Drive metadata result. Emaild can separately request folders and message properties. |
| Credential owner / type | HyprShelld Secret Service refresh credential |
| Endpoint trust | Fixed global endpoints and loopback callback; exact state, tenant, issuer, audience, and JWKS validation |
| Identity / scopes | Stable subject and verified tenant/client. Identity scopes plus exactly `Calendars.ReadWrite`, `Mail.ReadWrite` + `Mail.Send` + `User.Read` (older grants can renew without `User.Read`), or `Files.ReadWrite`. |
| Renewal / reconnect | Require the same tenant and subject. Files also requires a nonempty drive ID matching the saved ID, if present. An empty or changed drive leaves the previous grant intact. |
| Pause / removal | Enabled Emaild profiles use private Graph Mail access-token leases for manual refresh, opt-in scheduled inbox checks and on-demand reading. Email removal requires safe Emaild pause/retirement. No Calendar EDS or Files consumer exists. |
| Automated evidence | `microsoft-crypto`, `google-callback`, `microsoft-provider`, and Microsoft transaction cases in `accounts-service` |
| Live evidence | **Pending authorized live check** — no tenant policy, registration, consent, MFA, or refresh was exercised. |
| Limits | Global Entra cloud only. Emaild validates continuations against the original Graph endpoint. No Calendar or Files consumer. |

### Fastmail browser identity and JMAP Email

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Fastmail OAuth and JMAP session endpoints; project registration; JMAP Core, Mail, and Submission capabilities |
| Operations | Connection checks one personal account and its capabilities. Emaild can separately request Mailbox/get, Email/query and Email/get metadata. |
| Credential owner / type | HyprShelld Secret Service rotating refresh credential |
| Endpoint trust | Fixed HTTPS endpoints and loopback callback; one bounded, non-read-only personal account required |
| Identity / scopes | Stable JMAP personal account ID. Identity uses Core only; Email requires exactly Core, Mail, and Submission scopes/capabilities. Separate DAV/password services are not inferred as the same identity. |
| Renewal / reconnect | Durable `renewalPending` is written before the single-use refresh; an interrupted uncertain rotation requires reconnect. Identity must remain the same. |
| Pause / removal | Enabled Emaild profiles use private JMAP access-token leases for manual refresh, opt-in scheduled inbox checks and on-demand reading. Email removal requires safe Emaild pause/retirement. |
| Automated evidence | `fastmail-provider`, Fastmail uncertainty/rotation cases in `accounts-service`, and shared CalDAV/mail/WebDAV suites |
| Live evidence | **Pending authorized live check** — no project registration or account was used. |
| Limits | Only selected message bodies are read. Both JMAP and SMTP sending require an explicit Outbox confirmation. OAuth, CalDAV, IMAP/SMTP and WebDAV credentials remain independent. |

### Fastmail Notes

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Qt TLS and IMAP, Camel MIME parsing and passive HTML extraction with libxml2 |
| Operations | List and read Apple mail notes from the verified Notes folder. Notepadd previews formatting and embedded images from the local message. Explicit publication appends a new text note. Existing messages and flags are left alone. |
| Credential owner / type | Online Accounts reads the tested incoming Mail app password from Secret Service. Notepadd receives only note data. |
| Endpoint trust | Certificate and hostname verification for `imap.fastmail.com:993` over TLS 1.2 or newer. No server override in requests. |
| Identity / scopes | Separate Notes opt-in bound to the exact account, incoming service, login and credential generation. The app password can access the entire mailbox. Browser sign-in alone is insufficient. |
| Renewal / reconnect | Replacing the incoming grant requires new consent. Each generation has a separate local collection. |
| Pause / removal | Turning off Notes cancels pending requests. An APPEND already submitted can complete. Keep or remove downloaded copies separately in Notepadd. |
| Automated evidence | `note-accounts`, `accounts-client`, `qml-online-accounts-basic`, `fastmail-note-mime`, `fastmail-notes-provider`, `notepadd-sync`, `notepadd-image`, `notepadd-markup`, `notepadd-preview` and `notepadd-view` |
| Live evidence | **Pending authorized live check** for native publication and subsequent Apple Notes display. Read-only IMAP observations confirmed sample note headers, formatting and image parts. |
| Limits | Only UUID-bearing Apple mail notes, up to 10,000 candidates and 8 MiB per MIME record. Preview accepts up to 2 MiB of source text and 16 embedded image parts, with at most 8,388,608 rendered pixels across the note. No remote deletion, pinning, automatic merge or replay of unconfirmed uploads. |

### Dropbox Files

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Project-owned Dropbox OAuth 2 registration and Dropbox API v2 |
| Operations | Current-account identity plus latest root cursor acquisition only; the cursor is neither followed nor persisted |
| Credential owner / type | HyprShelld Secret Service refresh token bound to the client and stable `dbid:` identity |
| Endpoint trust | Fixed HTTPS endpoints, manual redirects, PKCE/state, fixed IPv4 loopback callback |
| Identity / scopes | Stable Dropbox account and root namespace; exact account-info, metadata-read, content-read, and content-write scopes |
| Renewal / reconnect | Staged refresh; same account required. |
| Pause / removal | Files-only local account; disconnect removes it locally and does not claim remote revocation. No Files consumer exists. |
| Automated evidence | `dropbox-provider` and `registeredDropboxFilesOwnsItsAccountAndCanDisconnect` in `accounts-service` |
| Live evidence | **Pending authorized live check** — no registration, account, or refresh was used. |
| Limits | No listing, cursor continuation, content, sharing, transfer, mount, offline sync, or index |

### Proton Mail Bridge

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Trusted canonical Bridge executable at final versions from 3.26.0 to below 4.0.0; production Camel IMAP/SMTP |
| Operations | Executable/version qualification and one authentication check per local mail endpoint |
| Credential owner / type | Bridge owns the cloud session. HyprShelld retains only the Bridge-generated local mail password and exact certificate pin. |
| Endpoint trust | Numeric `127.0.0.1` only, mandatory TLS/STARTTLS, and exact SHA-256 self-signed certificate pin |
| Identity / authorization | Verified local mailbox label, session owner UID, and fixed `default` slot; not a verified Proton person identity |
| Renewal / reconnect | No cloud refresh by HyprShelld. Reconnect copies currently displayed Bridge details and revalidates both endpoints. |
| Pause / removal | Emaild may use the qualified local password-role lease only after explicit enablement. Pause/removal is receipt- and generation-bound; it never starts, stops, logs out, updates or deletes Bridge state. |
| Automated evidence | `proton-bridge-companion`, production Camel loopback fixture, Proton Mail lifecycle cases in `accounts-service`, and encrypted Emaild fixtures in `emaild-smtp` and `emaild-smtp-send` |
| Live evidence | **Pending authorized live check** — no real Bridge installation/account was used. |
| Limits | Emaild uses the authenticated local SMTP address and looks up the provider-filed Sent copy without appending. Supported versions are restricted. Mailbox and Proton Drive root are separate account records. |

### Proton Drive CLI

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Official `proton-drive` 0.8.0 from a trusted non-symlink executable/directory chain |
| Operations | Exact `version`, then `filesystem info /my-files --json` only |
| Credential owner / type | The companion owns its OS-keyring `auth-session`; HyprShelld stores no token, only bounded UID/slot/root/display/version metadata |
| Endpoint trust | No HyprShelld network endpoint; sanitized child environment, file identity recheck, bounded output/time, and descendant termination |
| Identity / authorization | Current Unix user, one session slot, and root resource ID; not a verified Proton person identity |
| Renewal / reconnect | Companion owns renewal. Reconnect must retain the same root. |
| Pause / removal | Local reference removal only; HyprShelld never logs the companion in/out or removes its keyring/cache. |
| Automated evidence | `proton-drive-companion` and Proton Drive lifecycle cases in `accounts-service` |
| Live evidence | **Pending authorized live check** — no CLI login or upgrade was used. |
| Limits | One current-user slot; no names, listing, transfers, mount, synchronization, or indexing |

### Experimental iCloud Drive

| Field | Qualified behavior |
| --- | --- |
| Dependency / protocol | Community rclone iCloud backend, exactly rclone 1.75.1, using private Apple web interfaces |
| Operations | Drive service/session initialization only (`drive-service-validation`) |
| Credential owner / type | HyprShelld Secret Service passwordless adapter session; optional primary password in a separate explicit-retention item; verification code is ephemeral |
| Endpoint trust | Trusted canonical executable and directory chain; descriptor-verified private tmpfs runtime; isolated temporary config/cache; no ordinary `/tmp` or persistent fallback |
| Identity / authorization | Private binding to the selected primary iCloud Calendar/Email identity; random public connection ID; no Apple identifier or hash is projected |
| Renewal / reconnect | Closed trusted-device or one-number SMS challenge; same account binding required. Security-key-only and multi-number SMS flows fail closed. |
| Pause / removal | No Files consumer or pause state. Disconnect removes only HyprShelld's session and optional retained password, not an Apple remote session. |
| Automated evidence | `icloud-drive-adapter`, iCloud split-credential/binding/removal cases in `accounts-service`, and Online Accounts QML suites |
| Live evidence | **Pending authorized live check** — no Apple account, ADP, MFA, or rate-limit scenario was used. |
| Limits | **Experimental**; no root discovery, metadata, names, listing, read, write, transfer, sharing, mount, offline sync, or indexing |

## Provider/service disposition

| Provider or route | Calendar | Email | Files | Disposition |
| --- | --- | --- | --- | --- |
| Nextcloud | CalDAV connection and opt-in EDS sharing | Explicit external IMAP/SMTP only | WebDAV metadata check | **Implemented**; no mailbox inference |
| iCloud | CalDAV app password and opt-in EDS sharing | Fixed IMAP/SMTP app password | Service-validation-only rclone path | Calendar/Email **Implemented**; Files **Experimental** |
| Yahoo | CalDAV app password and opt-in EDS sharing | Fixed IMAP/SMTP app password | Not offered | Calendar/Email **Implemented**; Files **Intentionally unsupported** because Yahoo has no qualified drive service |
| Fastmail | Separate CalDAV app password | JMAP grant or fixed IMAP/SMTP app password | Fixed WebDAV app password | **Implemented** as independent credentials; cross-method identity is not inferred |
| mailbox.org | Use explicit Custom CalDAV | Fixed IMAP/SMTP | Fixed WebDAV | Email/Files **Implemented**; branded Calendar adapter **Deferred** |
| Synology NAS | Not inferred | Explicit endpoints from an installed mail package | Explicit HTTPS WebDAV Server root | Email/Files **Implemented conditionally**; Calendar and gated Drive API **Deferred** |
| Custom server | Explicit CalDAV | Explicit IMAP/SMTP | Explicit HTTPS WebDAV | **Implemented conditionally**; the user supplies exact authorities |
| Google | Separate provider Calendar grant; no EDS consumer | Gmail grant and optional Emaild header sync | Drive grant; no consumer | Connection grants and Emaild metadata **Implemented**. Calendar and Files consumers **Deferred** |
| Microsoft | Separate Graph Calendar grant; no EDS consumer | Graph Mail grant and optional Emaild header sync | Graph Files grant; no consumer | Connection grants and Emaild metadata **Implemented**. Calendar and Files consumers **Deferred** |
| Dropbox | Not offered | Not offered | Files grant; no consumer | Files connection **Implemented**; Calendar/Email **Intentionally unsupported** because Dropbox does not offer them |
| Proton | Conditional: writable account connector unavailable; official share URL is a future read-only Calendard subscription | Official Bridge link | Official Drive CLI link | Email/Files **Implemented companion links**; Calendar **Deferred**, not advertised as writable |
| ownCloud | No branded path | No branded path | Explicit WebDAV may work when independently configured | **Deferred**: Classic/Infinite Scale deployment and identity differences are not silently treated as Nextcloud compatibility |

Contacts/CardDAV, chat, tasks, photos, browser-only provider documents, and a
HyprShelld cloud account are outside this foundation's scope.

## Automated acceptance matrix

| Gate | Current automated evidence | Live evidence |
| --- | --- | --- |
| Registry migration, future-version rejection, failed write/rollback, graph and cleanup reachability | `account-store`, `accounts-service` | Not required for provider interoperability |
| Vault lock/unavailable state, typed envelopes, generation replacement, cleanup retry, unrelated-secret preservation, sentinel exclusion | `credential-vault`, `accounts-service`, `accounts-dbus` | Real GNOME Keyring persistence remains opt-in and is not claimed here |
| Callback state, PKCE, nonce, issuer, audience, tenant, subject, wrong account, partial consent, token rotation and stale/cancelled work | Google/Microsoft/Fastmail/Dropbox provider and service suites | **Pending authorized live check** |
| TLS policy, unsafe redirects, malformed or over-size JSON/XML, network/timeout, 429 plus `Retry-After` no-auto-replay, pagination/link non-following | Nextcloud/CalDAV/WebDAV and registered-provider suites | **Pending real TLS/provider check** |
| Mandatory TLS/STARTTLS, authentication mechanism, pinned loopback certificate, downgrade refusal, bounded IMAP metadata, and no message-content access | Production Camel loopback fixture plus `mail-probe`, covering both implicit TLS and STARTTLS for IMAP and SMTP | **Pending provider and Bridge check** |
| Dependency/executable missing, unsafe replacement, wrong version, bounded output, child cancellation and no companion session mutation | Proton Bridge/Drive and iCloud adapter suites | **Pending installed companion check** |
| Pause/removal during activity, no post-boundary publication, uncertain outcome retention, cross-service independence | `accounts-service`, `accounts-calendar-isolated`, EDS credential module tests | Qualified private-EDS rerun passed on 2026-09-28; authorized-provider live acceptance remains pending |
| Settings keyboard, focus reveal, accessible labels/status, compact/wide, LTR/RTL, light/dark, missing registration/dependency, experimental states | `qml-online-accounts-basic` and Online Accounts visual suites at scale 1 and 1.25 | Human screen-reader/provider-sign-in review remains pending |
| Packaging includes every connector test and installs end-user plus technical references | `arch-package-contract`, `staged-install`, and package `check()` connector selection | No package installation performed in this slice |

Synthetic tests deliberately use reserved identities, fake provider replies,
controlled executables, private buses, and temporary storage. They must never
contain a real refresh token, password, verification code, event, message, or
file. A passing sign-in fixture certifies only the operation it exercises.

## Authorized live acceptance still required

No live provider account was used for this record. Each future run must use an
authorized disposable account or isolated test tenant and record provider,
date, exact application/companion version, registration status, operation, and
cleanup result without recording credentials or private content.

The live matrix is:

1. cold sign-in, cancellation, denial, MFA/security policy, and wrong-account
   selection;
2. restart, keyring relock, expiry/refresh, provider revocation, password
   change, and multi-account separation;
3. each independently authorized endpoint or service, including empty and
   read-only resources;
4. connection check, reconnect, disconnect, account removal, and remote grant
   cleanup disclosure;
5. Calendar CRUD, recurrence, invitations, offline/conflict behavior only for
   a separately qualified consumer;
6. Mail folders/messages/bodies/attachments, provider-specific synchronization,
   drafts, send and delivery only after each Emaild adapter is separately
   qualified; the current profile/lifecycle/lease contract is not content proof;
7. Files listing/read/write/large transfer/resume/share/conflict/offline only
   after the future Files engine has its own contract; and
8. companion upgrade plus experimental iCloud ADP and rate-limit behavior.

Successful login is not evidence for content CRUD, safe deletion, invitation
delivery, message delivery, conflict resolution, or a resumable transfer.

## Application handoff

The public snapshot is a control-plane observation, not a credential or data
API. The exact current and future-consumer rules are frozen in the
[Online Accounts consumer contract](online-accounts-consumer-contract.md).

Explicitly shared CalDAV sources enter the calendar data plane through the native
EDS credential module. Google and Microsoft Calendar grants remain
connection-only. Emaild receives a versioned, typed, non-secret profile with
exact service identity and receipt. Its private lease carries a password
for the requested role or a short-lived provider access token. Reconciliation,
component authority, two-phase pause, dirty/outbox retention and safe retirement
are implemented. Gmail, Microsoft Graph and Fastmail JMAP use the API lease for
confirmed submission, status checks and Sent synchronization. IMAP/SMTP and
Bridge use the outgoing role for address verification and confirmed submission,
and the incoming role for message reads, attachment downloads and Sent checks.
Explicit read, star and message organization actions use the existing API
or incoming role. Mail stays in the originating account. Reversals recheck
the same binding, source and destination before making another change.
Emaild handles read-only folders, partial updates and expired access without
requesting additional scopes or sending an outgoing credential.
Files stays consumer-off until it gains an equally qualified binding
and engine. No generic
secret-returning D-Bus method, generic HTTP proxy, raw rclone command or QML
credential path is permitted.
