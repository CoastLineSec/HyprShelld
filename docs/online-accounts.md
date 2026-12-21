# Online Accounts

[User guide](index.md) · [Settings basics](settings.md)

Connect an existing account in **Settings → Online Accounts**.
HyprShelld verifies the connection and securely retains the credentials or
service references it owns on this computer. Companion-managed services keep
their sign-in state with their companion. You can connect several accounts,
including accounts on different Nextcloud servers.

Choose a provider card, then choose the service you want and review its access
before connecting. Account identity, Calendar, Email, Files, Contacts and Notes have
independent permissions. For [Contacts](#connect-an-address-book), use the
separate address book setup below.

| Provider | Account / Calendar | Email | Files |
| --- | --- | --- | --- |
| Nextcloud | Browser sign-in; saved accounts can discover CalDAV calendars. | Explicit IMAP and SMTP servers for the actual mailbox host. | WebDAV root check using the retained Nextcloud authorization. |
| Apple / iCloud | CalDAV with an app-specific password. | Fixed iCloud IMAP/SMTP endpoints with an app-specific password. | Experimental iCloud Drive adapter with a separately authorized, service-validation-only session. |
| Yahoo | CalDAV with an app password. | Fixed Yahoo IMAP/SMTP endpoints with an app password. | Yahoo Files is not offered. |
| Fastmail | CalDAV app password, or optional browser account sign-in. | A saved browser account can authorize JMAP Mail, or use fixed IMAP/SMTP endpoints with an app password. | Fixed Fastmail Files WebDAV root with an app password. |
| mailbox.org | Use Custom CalDAV when the account exposes a compatible Calendar endpoint. | Fixed mailbox.org IMAP/SMTP endpoints. | Fixed mailbox.org WebDAV root. |
| Synology NAS | Calendar is not inferred from NAS login. | Explicit IMAP/SMTP endpoints from an installed mail package. | Explicit HTTPS root from an installed WebDAV Server package. |
| Custom server | Explicit CalDAV connection when supported. | Explicit IMAP/SMTP endpoints. | Explicit HTTPS WebDAV collection root. |
| Google | Registration-gated identity sign-in; a saved account can separately authorize Calendar. | Separate Gmail authorization. | Separate Google Drive authorization. |
| Microsoft | Registration-gated identity sign-in; a saved account can separately authorize Graph Calendar. | Separate Microsoft Graph Mail authorization. | Separate Microsoft Graph Files authorization. |
| Dropbox | No Calendar service. | No Email service. | Registration-gated Dropbox Files authorization. |
| Proton | Proton Calendar is not connected. | Link a separately signed-in, official Proton Mail Bridge installation. | Link an existing session in the official Proton Drive CLI. |

Each saved account has separate **Calendar**, **Email** and **Files** service
cards. Compatible accounts also have a **Contacts** card. Notes access is
separate for [Nextcloud](#turn-on-nextcloud-notes) and
[Fastmail](#turn-on-fastmail-notes).
These cards distinguish what the provider offers from what this build
implements, what you authorized, whether the connection was checked, and
whether an application is using it. A successful account sign-in is therefore
not shown as blanket access to every provider service.

Calendar keeps its existing connection, check and sharing controls for qualified
CalDAV connections. Registered Google and Microsoft Calendar authorization is
saved independently; it does not publish an EDS source or enable event sync.
Supported Email and Files cards provide explicit **Connect**, **Check**,
**Reconnect** and **Disconnect** actions. Standards-based Email authenticates
the configured IMAP and SMTP endpoints once; standards-based Files reads only
the configured WebDAV root's metadata. Provider API checks read bounded account,
mailbox, calendar-root, drive-root or cursor metadata. None automatically
enables a consumer: no events or mail are downloaded, no message is sent, no
files are listed or transferred, and no mount, offline sync or Searchd indexing
is started. Calendar sharing, Emaild access and **Show in Files** each require
a separate choice. The **Security & connection** card identifies the sign-in method, server, local
secret-storage state and last successful check.

Google, Microsoft, Fastmail and Dropbox browser authorization require the
corresponding project-owned HyprShelld native app registration. Settings explains
when one is unavailable; calendar app-password connections, standards-based
services and Nextcloud remain available. One missing registration never blocks
an unrelated provider. Real-provider interoperability and provider consent
approval still require qualification with authorized test accounts.

**A verified calendar connection is not event synchronization.** CalDAV
connections save the authenticated principal, calendar home and available
calendar names; event downloading requires a separate **Enable calendar
sharing** confirmation. Registered Google and Microsoft connections retain only
provider API authorization and bounded root metadata, with no sharing control.
With the qualified CalDAV backend, shared sources are available to
[Calendard](calendard.md) and compatible same-user EDS calendar clients. An
Email connection checks the sign-in. [Emaild](emaild.md) and Fastmail Notes
each require their own opt-in. Emaild creates a private profile without
requesting folders or messages. Choose [Sync inbox](emaild.md#check-your-inbox)
in Emaild to load the account's folders and Inbox headers. The [Files application](files.md) browses local folders independently.
Connecting Email leaves address books alone. You do not need a separate
HyprShelld cloud account.

## What applications can use today

| Connection | Available to applications now | What remains separate |
| --- | --- | --- |
| Contacts | [Contactsd](contactsd.md) syncs saved Google contacts, Microsoft contact folders and selected Fastmail, Nextcloud, iCloud, mailbox.org, Synology and custom CardDAV books. Writable books accept offline edits. | Approve suggestions separately for each Emaild sending profile and address book. |
| Shared CalDAV calendars | Calendard and compatible Evolution Data Server clients can use the exact managed calendar sources after you enable sharing. | Google and Microsoft provider-API calendars are connected but are not yet published to an event-sync consumer. |
| Email | Enable Emaild separately. Manual refreshes and optional [scheduled inbox checks](emaild.md#schedule-inbox-checks) support IMAP, Proton Mail Bridge, Gmail API, Graph Mail and Fastmail JMAP. [All Inboxes, All Sent and All Trash](emaild.md#check-your-inbox) combine mail across accounts. [Search synced mail](emaild.md#search-synced-mail) checks saved headers and cached text locally. You can [mark messages as read or unread and manage stars](emaild.md#mark-messages-and-manage-stars) individually or in batches. You can also [archive, move and restore messages](emaild.md#organize-messages). | Emaild loads formatted mail on demand with a plain-text fallback and keeps a bounded [offline copy](emaild.md#read-a-message). Remote content stays blocked. You can [download and save received attachments](emaild.md#download-received-attachments) on demand. [Replies and forwards](emaild.md#reply-or-forward-a-message) stay in the selected account’s local drafts. [Default From addresses](emaild.md#choose-a-from-address) are available for Gmail and Fastmail JMAP. Browser-connected Gmail, Microsoft and Fastmail JMAP accounts can [send a confirmed message](emaild.md#send-a-message) and sync its Sent copy. [Send with SMTP](emaild.md#send-with-smtp) using a verified outgoing email address on IMAP/SMTP or Proton Mail Bridge accounts. |
| Notes | Notepadd syncs [Nextcloud](notepadd.md#sync-with-nextcloud) notes and can read and publish new [Fastmail](notepadd.md#use-fastmail-notes) notes. | Choose **Turn on Notes…** for each account. Scratch Pad stays local. |
| Files | The connection check validates only the provider resource or WebDAV root described on its service card. | Enable **Show in Files** separately for each supported drive. The [Files application](files.md) lists folders when you open the drive. |
| Experimental iCloud Drive | No file access is published. The current adapter validates only its protected service session. | Root discovery, listing, download and every write operation need separate qualification before a Files consumer may offer them. |

Disabling Calendard does not pause calendar sharing. Disabling Emaild safely
quiesces its engine and retains its profiles; it does not remove an account or
disconnect Email. Use the service card's own sharing, Emaild access or
disconnect control when you intend to change account access. Searchd does not
index cloud account metadata or content merely because a connection is saved.

## Show a drive in Files

**Proton Drive and experimental iCloud Drive** do not offer **Show in Files**.
The Proton CLI confirms a signed-in session and root metadata. The iCloud
adapter checks its service session only. Neither grants the file manager
access to your folders or file contents.

1. Select a connected account (Nextcloud, Fastmail, mailbox.org, Synology, custom WebDAV, OneDrive, Dropbox, Google Drive) and choose **Connect Files**. Wait for the
   connection check to finish.
2. Enable **Show in Files** on its Files card. If the option is disabled,
   check **Settings → Components → Shell Applications → Files**.
3. Open the drive in Files. It can read and change items within the connected
   collection as permitted by the server. Showing the drive does not enable
   offline synchronization or indexing.

Turn off **Show in Files** to withdraw access without disconnecting the
provider. The next connection or replacement credential needs a new approval.
Keep any pending local work before disconnecting. Choosing a different account
does not transfer permission to it.

## Connect an address book

1. In **Settings → Online Accounts**, choose **Add Contacts account**. If
   you have already connected address books, choose **Contacts accounts**,
   then **Add Contacts account**. To link Contacts to a compatible saved
   account, select it and choose **Connect Contacts** on its Contacts card.
   Existing Calendar, Files and Email credentials stay separate.
2. Name the connection and choose how to sign in.
   - For **Fastmail** with **Browser sign-in**, choose **Sign in** and
     approve Contacts in your browser. This method supports Fastmail groups
     and contacts in multiple address books. **Cancel sign-in** stops setup
     before you save the connection.
   - For **Fastmail** with **App password**, enter your full username and
     an app password with Contacts access. Choose **Find address books**.
     This uses CardDAV and works without a Fastmail browser registration.
   - For **Google**, choose **Read only** (the default) or **Read and edit**,
     then **Sign in**. Approve the separate Contacts permission in your
     browser. A build configured for Google sign-in is required.
   - For **Microsoft · Outlook and Microsoft 365**, choose **Read only**
     (the default) or **Read and edit**. Choose **Sign in** and approve
     access in your browser. Microsoft sign-in must be configured in the build.
   - For other providers, use the [CardDAV settings](#carddav-settings) below,
     then choose **Find address books**.
3. Review the book names and edit permissions. Every book starts unchecked on
   discovery. Changes you sync to a writable shared book can affect other
   people. Select only the books you want and choose **Connect**. Online
   Accounts stores the credential in the system keyring.
4. In [Contacts](contactsd.md), open **Organize → Online address books**.
   Choose a book and **Sync now**. Sync can upload changes from writable
   books. Open the book’s **Settings** to [schedule sync or restrict
   uploads](contactsd.md#schedule-sync-and-control-uploads). Sharing
   suggestions with Emaild requires a separate approval.

**Contacts accounts** lets you change selected books, pause, resume, reconnect
or disconnect each Contacts connection. Pausing retains downloaded contacts
and pending edits. Resuming lets those edits upload during sync. Use
**Reconnect** to discover additional books, replace a credential or renew
a connection marked **Reconnect required**.

For Google, the **Contacts** book contains saved contacts and their contact
groups. HyprShelld uses the [People API](https://developers.google.com/people/api/rest/v1/people.connections/list)
with the contact source selected. It excludes Other Contacts and organization
directories. With **Read and edit**, syncing can add, update and delete people
in Google Contacts. To change access, choose **Reconnect**, select the new
permission and review the book again. Sync pending edits before switching
to read-only access.

For Outlook and Microsoft 365, select each
[contact folder](https://learn.microsoft.com/en-us/graph/api/user-list-contactfolders?view=graph-rest-1.0)
you need. Selecting a parent leaves its subfolders unselected on initial
setup. Only saved personal contacts are in scope. Suggested people and the
organization directory stay separate. Microsoft grants access at account
level. Your selection controls which folders HyprShelld syncs. Choose
**Reconnect** to discover new folders or change the permission.

To switch a Fastmail connection between browser sign-in and an app password,
sync pending edits first. Choose **Reconnect** on the original entry, select
the new method, confirm **Replace this connection** and review the books
again. Browser sign-in requires a registered build and either a standalone
Contacts connection or a linked Fastmail browser account. If another entry
uses a different method, only confirm **This is a different Fastmail account**
when the accounts really are separate. Two connections to the same address
book can show duplicate contacts.

Disconnect Contacts before removing a linked account. Disconnecting revokes
the local grant and queues its credential for removal. A locked keyring can
delay cleanup. Deselecting or disconnecting a book removes unchanged local
copies when Contacts refreshes its book list. Recover pending edits with
**Save a local copy**. Remote contacts stay on the server. For provider-side
revocation, remove the app password or withdraw the browser grant in the
provider's account settings.

### CardDAV settings

| Choose | What to enter |
| --- | --- |
| **Nextcloud** | Your HTTPS server address including any installation path, your Nextcloud username and a [dedicated app password](https://docs.nextcloud.com/server/stable/user_manual/en/session_management.html). A linked account uses its saved server. Settings adds `/remote.php/dav/` once, so `https://cloud.example.org/team/` works for an installation under `/team/`. |
| **iCloud** | Your Apple Account email and a new [Apple app-specific password](https://support.apple.com/en-us/102654). Settings uses the fixed iCloud Contacts endpoint. Apple requires two-factor authentication to generate this password. |
| **mailbox.org** | Your primary email address and an [application password for CardDAV](https://kb.mailbox.org/en/private/addressbook-articles/caldav-cardav-review-article/). Settings uses `https://dav.mailbox.org/carddav/`. |
| **Synology NAS** | The [CardDAV URL from Synology Contacts](https://kb.synology.com/en-in/DSM/tutorial/How_to_use_CardDAV_to_sync_Synology_Contacts) and your credentials for that service. Copy the complete HTTPS address book URL, including the book path and any port such as `:5001`. |
| **Custom CardDAV server** | The HTTPS server or address book URL, your username and a dedicated app password when available. |

Check the host before entering credentials. Keep usernames and passwords out
of URLs. The **Nextcloud** preset excludes the
[system address book](https://docs.nextcloud.com/server/stable/admin_manual/groupware/contacts.html#system-address-book).
A **Shared** label appears when the server identifies another owner. Some
servers omit ownership information. Check the book name and **Can edit** or
**Read only** label even if there is no **Shared** label.

## Before connecting

Browser sign-in needs a default web browser. Connections whose credentials are
owned by HyprShelld need a persistent keyring implementing the desktop Secret
Service interface. The `libsecret` library is required; the library alone is
not a credential vault. GNOME Keyring is the reference provider. An existing
compatible provider can remain in use—do not start two competing Secret
Service providers. Companion-owned connections, such as the Proton Drive CLI,
keep their session in the companion's own credential store instead.

If you already use platformd-secretd, HyprShelld reaches it through that same
Secret Service interface. Selecting a keyring is a desktop-wide choice. Installing
HyprShelld leaves that choice with you. If a collection is locked when you remove
an account, unlock it and retry so HyprShelld can verify credential removal.

Use a persistent, password-protected keyring. HyprShelld does not create a
passwordless keyring, alter your login/PAM configuration, or fall back to a
plaintext credential file. Your desktop may ask you to unlock the keyring,
especially after automatic login. Cancelling that prompt does not connect the
account.

Email endpoint checks use Evolution Data Server's Camel library. This is a
protocol dependency, not the Evolution Mail application, and connecting Email
does not create a mail cache. WebDAV Files checks use the account service's
bounded HTTPS client and do not require or create a desktop filesystem mount.

Experimental iCloud Drive additionally requires the exact qualified
**rclone 1.75.1** executable at `/usr/bin/rclone`. HyprShelld uses a private,
temporary configuration and cache under a verified private, memory-backed
per-user runtime directory for each bounded adapter operation. It has no
ordinary `/tmp` or disk-directory fallback and never reads, changes or imports
your normal rclone configuration. If the runtime directory is unavailable or
unsafe, the adapter fails closed. Installing rclone does not connect Apple
access by itself. See
[Connect experimental iCloud Drive](#connect-experimental-icloud-drive) before
entering an Apple Account password.

Proton Email and Files are optional companion connections. Install and sign in
to Proton's official Bridge or Drive CLI yourself before linking it in Settings.
HyprShelld does not install, start, stop, sign in to, sign out of, update or
remove either companion. The two companions retain separate sessions and appear
as separate local accounts; HyprShelld does not infer that they belong to the
same person.

If you change the default keyring, unlock the previous keyring before checking
or removing a connection. HyprShelld will not report a credential as absent or
fully removed while another locked collection might conceal it. It does not
automatically unlock unrelated keyrings or move their contents.

## Add a Nextcloud account

1. Open **Online Accounts**, choose **Add account**, then select **Nextcloud**.
2. Enter the server's HTTPS base address, such as
   `https://cloud.example.com` or `https://example.com/nextcloud`.
3. Read the access explanation and choose **Continue**.
4. Unlock your credential keyring if prompted.
5. Complete Nextcloud's sign-in and approval in your browser. Passwords,
   passkeys and two-factor authentication stay with Nextcloud.
6. Return to Settings and wait for verification and secure saving to finish.

Do not enter a password or a share link in the server-address field. Invalid
certificates, HTTP addresses and native requests redirected outside the chosen
instance are refused. If a reverse proxy changes the advertised address, ask
the server administrator to correct its public HTTPS configuration.

Nextcloud supplies a dedicated app password. That credential may permit broader
account access even though initial sign-in uses only the account-identity endpoint.
It is stored directly in the keyring, not displayed in Settings. A
successful browser approval alone is not a completed connection: the identity
check and secure local save must also succeed.

You can cancel while sign-in is pending. Closing or leaving the page cancels
unfinished sign-in or checks; it does not undo a connection already committed.
An interrupted browser flow must be started again after the account service
restarts. Previously saved accounts are retained.

To connect calendars, select the saved Nextcloud account and choose **Connect
calendars**. HyprShelld uses its retained app password to discover the server's
calendar home and calendars. No second password or browser sign-in is needed
unless the original credential has been revoked. Calendar access is checked
separately; an account identity check alone is not evidence of calendar access.

### Turn on Nextcloud Notes

1. Select the saved Nextcloud account in **Settings → Online Accounts**.
2. Choose **Turn on Notes…**, check the account and read the access summary.
3. Confirm **Turn on Notes**. Open **Notepadd → Notes** and choose the
   account to [check sync and work offline](notepadd.md#sync-with-nextcloud).

Notes starts off for each account. Online Accounts uses the saved Nextcloud
app password for this connection. The password may cover more services than
Notes. Notepadd receives note data without receiving the password. Turning on
Notes permits downloads, edits and deletions. It leaves Files, Contacts and
Calendar access unchanged. The server needs the Nextcloud Notes app with
[Notes API](https://github.com/nextcloud/notes/blob/main/docs/api/v1.md) 1.2 or later.

Choose **Turn off Notes…** and confirm to stop access. Removing the account
or replacing its sign-in also ends this connection. An operation already sent
may still complete. In Notepadd, choose what to do with the disconnected
collection. Signing in again and turning Notes back on starts a new collection.

### Turn on Fastmail Notes

1. In **Settings → Online Accounts**, select the Fastmail account with a
   verified [Email connection](#connect-email) using IMAP and a Fastmail
   Mail app password. To add one, choose **Add account → Fastmail → Email**.
   Browser sign-in and calendar access alone cannot enable Notes.
2. Choose **Turn on Notes…** and check the incoming login. The app password
   can access the whole mailbox. Online Accounts handles the password and
   limits this integration to the Notes folder. Emaild stays independently
   controlled.
3. Confirm **Turn on Notes**. In [Notepadd](notepadd.md#use-fastmail-notes),
   open **Notes** and select the Fastmail collection. It downloads supported
   notes for offline use. Choose **View Original** to see formatting and
   embedded pictures. Publishing a text copy requires a separate action.

Choose **Turn off Notes…** to stop access. Replacing the incoming credential
or removing the connection also ends the grant. An upload already sent can
still finish. Choose what to do with the disconnected copies in Notepadd.

## Connect Apple, Yahoo, Fastmail or custom calendars

1. Choose **Add account**, select the provider and continue to its access review.
2. For Fastmail, leave **Calendar connection** selected. For **Custom CalDAV**,
   enter the HTTPS CalDAV address supplied by your administrator or provider.
3. Enter the provider's login name and a dedicated app password. Do not enter
   your main account password, a passkey, or a two-factor authentication code.
4. Review the access explanation, choose **Connect**, and unlock the keyring
   if prompted.
5. Wait for verification and secure saving. Select the account to see the
   discovered calendar names and connection status.

Provider addresses for Apple, Yahoo and Fastmail are built in, not editable.
Their verified calendar connection identifies the authenticated CalDAV principal;
it is not a general provider identity token or proof of a verified email address.
An authenticated calendar home can be empty. Discovering zero calendars is
different from a rejected password or a server that does not support discovery.

### Apple / iCloud

Use your Apple Account identifier and an
[Apple app-specific password](https://support.apple.com/en-us/102654).
Generating one requires two-factor authentication on the Apple Account. Changing
or resetting the main account password revokes app-specific passwords; reconnect
with a newly generated one. This is iCloud Calendar access, not **Sign in with
Apple**, iCloud Drive or Contacts access. The experimental Drive connection
below is authorized and retained separately.

HyprShelld permits only iCloud's bootstrap and qualified numeric calendar-pool
hosts over HTTPS. A later provider move that changes the saved principal URL is
not silently accepted as the same account. Verify the account in Apple's own
site before removing the local connection and adding it again; remote calendars
are not deleted by local removal.

### Yahoo

Use your Yahoo login and a
[Yahoo app password](https://help.yahoo.com/kb/technical-support/generate-password-access-yahoo-mail-sln15241.html).
Yahoo may restrict app-password creation based on account eligibility; HyprShelld
cannot bypass that restriction. Changing the main password does not revoke the
app password: delete it separately in Yahoo's security settings.

### Fastmail

Use your full Fastmail username, including its domain, and a
[Fastmail app password](https://www.fastmail.help/hc/en-us/articles/360058752854-App-passwords)
with calendar access. Select the narrowest available permissions. The password
may permit additional services; HyprShelld's discovery operation does not use
them. Your plan must support CalDAV; Fastmail Basic does not.

An existing browser-signed-in Fastmail account can also use **Connect calendars**
to attach a separate app password. Confirm that you are connecting the intended
account. HyprShelld does not infer a match from email labels or replace its saved
browser authorization. The JMAP account ID and CalDAV principal remain separate.

### Custom CalDAV

Use the HTTPS discovery address and a dedicated credential supplied by your
server administrator. This connector supports Basic authentication over verified
TLS and discovery of a single calendar home with directly listed event calendars.
It does not support every authentication scheme, multiple calendar homes, or
recursively nested calendar layouts. No insecure HTTP or certificate bypass is
provided. Redirects to unrelated servers are refused; check the advertised public
address with the administrator if discovery fails.

## Connect Email

Choose **Add account**, select a provider, then choose **Email**. A saved
Nextcloud account can instead use **Connect email** on its Email card. Enter the
mailbox login and a dedicated app password. iCloud, Yahoo, Fastmail and
mailbox.org use fixed provider endpoints. Nextcloud, Synology and Custom server
connections require the actual IMAP and SMTP host, port and transport settings.
Nextcloud itself is not assumed to host the mailbox.

Both incoming and outgoing endpoints must use either implicit TLS or mandatory
STARTTLS. Opportunistic plaintext fallback and certificate bypass are not
offered. The outgoing server can use a different login or app password. When
both endpoints use the same credential, HyprShelld retains one typed keyring
secret bound to both exact transport-qualified endpoints; otherwise each gets
its own bound secret.

**Connect email** authenticates once to IMAP and SMTP. While establishing the
IMAP connection, the mail library may inspect protocol capabilities and bounded
namespace, subscription and `INBOX` metadata. It does not enumerate arbitrary
mailboxes, fetch message headers or bodies, send a test message, validate every
possible sender address, create a mail cache, or start a background mail
service. A successful SMTP login is not proof that a later message will be
delivered. The saved metadata is preparation for Emaild, not an enabled mail
application. After connecting, use **Enable in Emaild** on the Email card to
create a generation-bound profile. This explicit second action does not read
folders or messages. **Allow Emaild to run in the background** permits
checks and [delivery of messages you schedule](emaild.md#send-later)
with the window closed. Refresh stays manual until you
[schedule inbox checks](emaild.md#schedule-inbox-checks) in Emaild.
[New mail notifications](emaild.md#new-mail-notifications) require separate
opt-in for each scheduled account.
See [Give an account access](emaild.md#give-an-account-access).

For [SMTP sending](emaild.md#send-with-smtp), the outgoing login must be a
full email address accepted by the SMTP server. In Emaild, choose **Sync inbox**
to verify it. If your provider requires a username without a domain, you can
still read mail and save local drafts. Emaild cannot infer a sender from the
incoming login, an alias folder or the account label.

Use **Check email** to repeat the same bounded authentication probes. An offline,
TLS or authentication failure leaves the existing saved connection intact and
reports the service-specific problem. **Reconnect email** verifies a replacement
before committing it. **Disconnect** removes only Email and its dedicated local
credentials; independent Calendar and Files connections remain. Revoke the app
password separately at the provider when you also want server-side access
removed.

For Synology, use the direct or VPN-accessible servers configured by MailPlus or
Mail Server. A Synology account or QuickConnect label is not an IMAP/SMTP
endpoint. For Custom server, copy settings from the provider or administrator;
HyprShelld does not scan the local network or guess alternate mail hosts.

## Connect experimental iCloud Drive

First connect iCloud Calendar or Email, then select that saved iCloud account's
**Files** card and choose **Connect iCloud Drive**. Drive is deliberately
separate: connecting, checking, reconnecting or disconnecting it does not
replace the app-specific passwords used by Calendar or Email.

To keep the private Apple Account binding coherent, disconnect Drive before
reconnecting the primary iCloud Calendar identity, disconnecting a primary
iCloud Email service, or changing the incoming identifier of an Email-primary
iCloud account. Removing a secondary service and a password-only Email reconnect
using the same incoming identifier remain independent. CalDAV Calendar
connections are not independently removable; removing the entire local account
can still remove all its services together. Reconnect Drive afterward to
validate and bind a replacement session.

This adapter uses [rclone's community-maintained iCloud Drive backend](https://rclone.org/iclouddrive/)
and Apple's private web interfaces, which Apple can change without notice. It is
not **Sign in with Apple**, WebDAV or an official Apple desktop integration.
Only rclone **1.75.1** at `/usr/bin/rclone` is accepted. HyprShelld does not use
another executable from `PATH`, import browser cookies, or read your normal
`rclone.conf`. Refresh Online Accounts after installing or replacing rclone;
accountsd safely rechecks and pins the executable for each adapter operation.

Use this experimental primary-password flow only in a trusted local desktop
session. Settings sends the password and one-time verification reply to the
per-user account service over that user's session bus. This protects them from
other users and from persistence in the public account registry, but it is not
an application sandbox against malicious software already running as your Unix
user.

1. Enter the Apple Account identifier belonging to the selected iCloud account.
2. Enter the Apple Account's primary password—**not** the app-specific password
   used by Calendar or Email.
3. Leave **Keep my Apple Account password for reconnect** off unless you
   explicitly want that password retained in Secret Service. The protected
   Drive session is retained either way; without the password, expired trust
   requires you to enter it again.
4. Approve the sign-in on a trusted device and enter the verification code when
   requested. A verification code is used only by the active attempt and is
   never saved. SMS fallback currently works only when the Apple Account has one
   trusted phone number. If Apple requires choosing between multiple numbers,
   use trusted-device approval instead.
5. Wait for the bounded Drive service/session check and secure save to finish.

This experimental connection authorizes exactly **Drive service/session
validation**. It does not fetch Drive root metadata, list file or folder names,
download, upload, rename, delete, mount, synchronize or index anything. A green
**Connected** status confirms only that the protected session could initialize
the qualified Drive backend and service; it does not imply root access,
file-browser support or write support.

Advanced Data Protection can remain enabled, but rclone requires **Access iCloud
Data on the Web** to be turned on in Apple's settings. Approve any resulting
trusted-device prompt, then retry. HyprShelld cannot change this setting,
disable Advanced Data Protection, accept updated Apple terms, or change account
security. This version also fails closed for an unqualified
hardware-security-key sign-in flow. Repeated attempts after Apple rate-limits
sign-in make recovery slower; stop and try again later instead.

**Check Drive session** is non-interactive. If trust has expired, it reports
**Reconnect required** rather than opening a prompt loop. Reconnect validates a
replacement session and the same private Apple Account binding before replacing
the saved one. If password retention was previously enabled, reconnect can
explicitly use that Secret Service password without displaying or returning it;
clear the retention option during reconnect to remove it from the replacement
credential. The retained password and reusable adapter session are separate
Secret Service items. Routine **Check Drive session** operations read only the
session item and never request or deserialize the retained password. The reusable
adapter session never contains the real password or rclone's reversible
obscured form. A failed attempt leaves the previous Drive record and the
independent Calendar and Email connections unchanged.

**Disconnect Drive** forgets HyprShelld's protected local Drive session, any
opted-in reconnect password, and its local account-binding record. It does not
delete files or prove that Apple revoked the session remotely. Use Apple Account
security controls separately when remote revocation is your intent.

## Connect Files over WebDAV

Choose **Add account**, select Fastmail, mailbox.org, Synology or Custom server,
then choose **Files**. For a saved Nextcloud account, choose **Connect files** on
its Files card; HyprShelld derives that user's Files collection and reuses only
the retained Nextcloud authorization for that account. Fastmail and mailbox.org
use fixed WebDAV roots. Synology and Custom server require the exact HTTPS
collection address and dedicated credentials.

The Files check sends only `OPTIONS` and a depth-zero `PROPFIND` to the approved
collection root. Settings can retain its display name, advertised DAV classes
and methods, and quota metadata when the server supplies them. It does not list
children, follow a recursive tree, download or upload a file, make a folder,
move, rename or delete anything. It also does not create a mount, offline copy,
two-way synchronization job, or Searchd index.

Use **Check files** to refresh that root-only metadata. **Reconnect files**
verifies a replacement connection before committing it. **Disconnect** removes
only the Files connection and its dedicated local credential; it does not delete
remote files or affect independent Calendar and Email connections. Nextcloud
Files reuses the account's primary authorization, so disconnecting Files removes
only the service binding and leaves the Nextcloud account credential in place.

Synology WebDAV requires its WebDAV Server package and a direct or VPN-accessible
HTTPS address; QuickConnect is not a WebDAV collection URL. DSM two-factor
protection may not cover protocol access, so use a least-privileged account and
the server's documented controls. HyprShelld does not weaken TLS verification to
accept a misconfigured certificate.

## Connect Proton Mail Bridge

HyprShelld connects only to a separately installed, official Proton Mail Bridge.
The qualified versions are **3.26.0** and **3.27.0**, with the trusted core
executable at `/usr/lib/protonmail/bridge/bridge`. On Arch, install the official
[`protonmail-bridge` GUI package](https://archlinux.org/packages/extra/x86_64/protonmail-bridge/)
so you can sign in and export its certificate. That package depends on the core
package; `/usr/bin/protonmail-bridge-core` is a package symlink to the canonical
executable and HyprShelld does not qualify through that symlink.
Bridge requires a paid Proton Mail plan and its own supported credential store;
read [Proton's Linux Bridge guide](https://proton.me/support/bridge-for-linux).

1. Open Bridge, sign in there and keep it running. Passwords, two-factor codes
   and the Proton cloud session remain in Bridge; never enter them in Settings.
2. In Bridge, select the mailbox and copy its generated username or mailbox
   address, generated password, IMAP and SMTP ports, and connection mode.
3. In Bridge's advanced settings, use **Export TLS certificates** and retain the
   exported certificate. Do not give HyprShelld the exported private key.
4. Calculate the certificate's SHA-256 fingerprint:

   ```sh
   openssl x509 -in /absolute/path/to/cert.pem -noout -fingerprint -sha256
   ```

   Copy only the 64 hexadecimal characters after `=`. Separators and letter
   case are accepted, but do not paste the `sha256 Fingerprint=` label.
5. Open **Settings → Online Accounts → Add account → Proton → Email**, enter the
   Bridge-generated details, choose the matching TLS mode, then choose **Check
   and connect**.

Both endpoints are fixed to encrypted numeric loopback (`127.0.0.1`). The exact
certificate pin permits Bridge's local self-signed certificate without disabling
normal certificate verification elsewhere. HyprShelld authenticates to the
local IMAP and SMTP endpoints once. The IMAP library may inspect bounded
namespace, subscription and `INBOX` metadata, but it does not enumerate
arbitrary mailboxes, fetch message content or send a test message. HyprShelld
stores the Bridge-generated local password in the system keyring and stores the
exact certificate fingerprint and endpoint details as non-secret account
metadata. Bridge retains the Proton login, message cache and cloud credentials.

Keep Bridge running for **Sync inbox**, [sending](emaild.md#send-with-smtp)
and **Check status**. Emaild uses the address authenticated by Bridge and
looks for the copy that Proton files in Sent.

Use **Check email** while Bridge is running to repeat version, executable,
certificate and local endpoint checks. If Bridge changes its generated password,
ports, connection mode or certificate, choose **Reconnect email** and copy the
new complete set. Any other Bridge release is intentionally unavailable until
that exact version is qualified.

Disconnecting Email or removing this local account deletes HyprShelld's Bridge
credential and connection record. It does not stop Bridge, remove its account or
cache, sign out of Proton, or revoke the Bridge session. Manage those separately
in Bridge and your Proton account.

## Link Proton Drive CLI

HyprShelld links an existing session in the official **Proton Drive CLI 0.8.0**.
It does not bundle the CLI, and this project does not claim an Arch package for
it. Download the official Linux executable from
[Proton's Drive CLI guide](https://proton.me/support/drive-cli), verify that
`proton-drive version` reports the qualified version, and place the real
executable—not a symbolic link—in a trusted directory on the account service's
`PATH`. The executable and every parent directory must be owned by you or root
and must not be writable by other users.

Sign in yourself from a terminal, using the default Linux secret store:

```sh
proton-drive auth login
```

Complete Proton's browser flow, then open **Settings → Online Accounts → Add
account → Proton → Files** and choose **Check and link**. HyprShelld never sees
your Proton password or two-factor code and does not copy the CLI's token. It
runs the CLI only to confirm version 0.8.0 and read bounded metadata for the
`/my-files` root. It does not list filenames, upload or download a file, mount
the Drive, start synchronization, or enable Searchd indexing.

Version 0.8.0 exposes one `auth-session` credential slot per Linux user. The
saved connection represents that current-user CLI slot and its Drive root, not
a verified Proton person identity. Proton Drive and Proton Mail Bridge therefore
remain separate accounts in Settings even when you signed in to both with the
same Proton account.

Use **Check files** to test the same CLI session again. If you sign the CLI out
or replace its session, Settings asks you to link it again. **Reconnect files**
accepts only the original Drive root; after signing the CLI in as a different
account, remove the old local connection and add a new one. If you installed the
CLI after opening Settings and it is still unavailable, sign out and back in or
restart `hyprshelld-accountsd.service` so the user service receives the updated
`PATH`.

Disconnecting Files or removing the account only removes HyprShelld's local
reference. It does not run `auth logout`, delete the CLI's keyring entry, remove
its cache, stop a process or revoke the Proton session. Use the CLI and Proton's
account controls when you intend to do those things. Any other CLI release
remains unavailable until its exact behavior is qualified.

## Add a Google account

In a build configured for Google sign-in:

1. Open **Online Accounts**, choose **Add account**, then select **Google**.
2. Read the identity-only access explanation and choose **Continue**.
3. Unlock your credential keyring if prompted.
4. Complete Google's account selection, sign-in and approval in your browser.
5. Return to Settings and wait for identity verification and secure saving.

HyprShelld requests only `openid` and `email`, with retained authorization for
later checks. Contacts, Calendar, Gmail and Drive each require separate permission. Google
handles passwords, passkeys and two-factor authentication; none is entered in
Settings. Do not enter a client ID or client secret in Settings. Registration is
part of the build, not a personal account preference.

The Google account ID is the verified stable subject, not its email address.
Settings separately labels an email as verified by Google only when Google
returned that claim. An email label can change; it is not used to merge accounts.
Browser approval is not enough: a verified identity and usable renewal
credential must both be securely saved before a connection succeeds.

The browser returns to a temporary loopback listener on this computer. If the
callback cannot be opened, authorization is denied or identity verification
fails, Settings reports the failure instead of accepting an unchecked account.
Cancellation and page-close behavior are the same as for Nextcloud.

## Add a Microsoft account

In a build configured for Microsoft sign-in:

1. Open **Online Accounts**, choose **Add account**, then select **Microsoft**.
2. Read the identity-only access explanation and choose **Continue**.
3. Unlock your credential keyring if prompted.
4. Choose your personal Microsoft or work/school account in the browser and
   complete Microsoft's sign-in, approval and any two-factor prompts.
5. Return to Settings and wait for identity verification and secure saving.

HyprShelld requests `openid profile email offline_access`: account identity,
display labels and retained authorization. It does not request Outlook,
Calendar, OneDrive, `User.Read` or other content permissions. Passwords and
authentication codes stay in Microsoft's browser flow. Client registration is
part of the build, not a setting you fill in here.

Microsoft email and name labels are not identity keys or proof of a verified
email address. HyprShelld binds the signed account identity to its organization
(tenant) and app registration. Similar labels from different organizations
remain separate accounts.

Work/school policy can require administrator approval or block the connection.
Contact your organization if Settings reports a policy restriction; HyprShelld
does not bypass it or enroll this computer in device management. This provider
uses Microsoft's global cloud, not government, China or custom B2C authorities.

The browser callback must reach Settings on this same computer. A sign-in opened
only on a remote phone cannot complete its local callback. Cancellation works
as with the other providers; browser approval alone is not a saved connection.

## Fastmail browser account sign-in

In a build configured for Fastmail sign-in:

1. Open **Online Accounts**, choose **Add account**, then select **Fastmail**.
2. Select **Account sign-in only**, read the core-session access explanation and choose **Continue**.
3. Unlock your credential keyring if prompted.
4. Complete Fastmail's sign-in, two-factor authentication and approval in the
   browser on the computer running Settings.
5. Return to Settings and wait for session validation and secure saving.

HyprShelld requests only `urn:ietf:params:jmap:core`, not mail, calendar or file
permissions. It reads the authorized core session, requires exactly one
personal account and retains that account's ID. Zero or several personal accounts
cannot be accepted as an unambiguous connection. This is session/credential
validation, not an OIDC identity token or proof that an email address is verified.
Display labels are not used to merge accounts. This connection check reads no mailboxes or messages.

Client registration belongs to the build; do not enter an app password, API token
or your main Fastmail password for this browser flow. Browser approval alone is not a saved
connection. A persistent credential must also be securely retained. Interrupted
authorization starts again; interrupted renewal of a saved connection requires
**Reconnect**, as explained below. Local cancellation does not guarantee that
Fastmail revoked an authorization already approved in the browser.

## Authorize a provider service

After saving a Google or Microsoft identity, select the account and use
**Connect Calendar**, **Connect Email** or **Connect Files** on the matching
service card. Both providers also offer **Connect Contacts**.
A saved Fastmail browser account can similarly use **Connect
Email** for JMAP Mail or **Connect Contacts** for
[JMAP Contacts](https://www.rfc-editor.org/rfc/rfc9610.html#section-1.4.1).
Each action requests access to a single service.

| Provider service | Requested access | Validation performed before saving |
| --- | --- | --- |
| Google Contacts | Identity plus `contacts.readonly` or `contacts` | Verified Google subject and a People API metadata request for at most one saved contact. |
| Google Calendar | Identity plus Calendar read/write | Bounded calendar-list metadata request; no event is read. |
| Gmail | Identity plus Gmail modify access | Gmail profile metadata; no message is read or sent. |
| Google Drive | Identity plus Drive read/write | Drive account/storage metadata; no file is listed or transferred. |
| Microsoft Contacts | Identity plus delegated `Contacts.Read` or `Contacts.ReadWrite` | Verified subject, tenant and Outlook contact folder discovery. |
| Microsoft Calendar | Identity plus `Calendars.ReadWrite` | Bounded Graph calendar metadata; no event is read. |
| Microsoft Mail | Identity plus `Mail.ReadWrite`, `Mail.Send` and `User.Read` | Bounded Graph mail-folder metadata; no message is read or sent. |
| Microsoft Files | Identity plus `Files.ReadWrite` | Bounded Graph drive metadata; no file is listed or transferred. |
| Fastmail Contacts | JMAP Core and Contacts | Personal account, Contacts capability and address book metadata. Mail remains separate. |
| Fastmail Email | JMAP Core, Mail and Submission | JMAP session and personal Mail/Submission capabilities; no mailbox or message is read. |

Microsoft Email requests profile access (`User.Read`) to verify your primary
mailbox address for [sending](emaild.md#send-with-microsoft). Existing mail
connections keep their original permissions on renewal. Choose **Reauthorize
Email** to add profile access, then **Sync inbox** in Emaild. This permission
is separate from Microsoft sign-in, Calendar and Files.

Provider policy and the permissions on each calendar, mailbox or drive
determine which items you can change. Reauthorizing a connection cannot
grant write access to a read-only folder.

[Message updates](emaild.md#mark-messages-and-manage-stars) use the existing
Gmail modify, Microsoft `Mail.ReadWrite` or Fastmail Mail permission. Fastmail
checks read status and star permissions separately. For IMAP and Proton Mail
Bridge, the incoming mail server must allow the requested flag in that folder.
[Organizing mail](emaild.md#organize-messages) uses the same account connection.
A move requires permission to remove the message from its current folder and
place it in the destination. A shared folder may allow reading and starring
while refusing moves. IMAP and Bridge servers must support both `MOVE` and
`UIDPLUS`. These actions do not use SMTP.

Finish the browser flow with the same provider account shown in Settings. A
different Google subject, Microsoft subject/tenant, or Fastmail personal account
ID is rejected. The old service connection remains usable unless and until the
same identity, exact permission set, bounded metadata probe, keyring write and
local metadata save all succeed. Authorizing one service does not broaden the
other two.

Use the service card's **Check** action to repeat its identity and metadata
validation. **Reauthorize** verifies and securely stores a replacement before
retiring the old local credential. **Disconnect** removes only that local
service connection; it neither deletes provider data nor guarantees provider-side
revocation. Use the provider's connected-app controls when remote revocation is
also required.

Fastmail Calendar and Files remain app-password CalDAV and WebDAV connections.
Fastmail's public OAuth material does not establish a safe OAuth-to-DAV scope
mapping, so Settings does not pretend that its JMAP authorization covers those
protocols.

## Connect Dropbox Files

In a build configured for Dropbox sign-in:

1. Open **Online Accounts**, choose **Add account**, then select **Dropbox**.
2. Choose **Files**, review the access disclosure and continue in your browser.
3. Complete Dropbox sign-in, two-factor authentication and consent on the
   computer running Settings.
4. Return to Settings and wait for account/root validation and secure saving.

Dropbox is a Files-only account in HyprShelld. It requests account identity,
file metadata read, file content read and file content write permissions. The
initial check reads the current account and obtains a root metadata cursor; it
does not enumerate folders, download or upload a file, create a mount, start a
sync job, or enable Searchd indexing. The provider's Full Dropbox versus App
Folder access model is fixed by the project registration and is not silently
changed by a Settings toggle.

The saved identity is Dropbox's stable `dbid:` account identifier. Reconnecting
with another Dropbox account is rejected. Client registration belongs to the
build; do not paste an app key, access token or exported credential into Settings.
If the matching registration is absent, Dropbox is shown as unavailable while
all unrelated providers and saved local-removal actions continue to work.

## Check or reconnect

Select an account to view its identity and per-service details. **Check
connection** validates the account's primary saved authorization; for a
standards-only Email or Files account, it delegates to that primary service.
Browser accounts verify identity/session only. Calendar-only accounts repeat
calendar discovery. Attached services have their own **Check calendars**,
**Check email** and **Check files** actions so one unavailable endpoint does not
hide the state of the others. These checks do not enable a consumer. Previously
enabled calendar synchronization, scheduled Emaild inbox checks and scheduled
sends can continue independently. A connection check alone retrieves no messages or files.

| Status | What it means |
| --- | --- |
| Saved · not checked this session | The account record was restored; no fresh online check has been made. |
| Verified this session | The last requested account or calendar-connection check succeeded. Read its timestamp; this is not continuous monitoring or a general identity claim for CalDAV. |
| Server unavailable · account retained | The check could not complete. The saved account and credential were not deleted. |
| Keyring locked | Retry the action and unlock the keyring when prompted. |
| Reconnect required | Authorize a replacement credential using **Reconnect**. |
| No drive available | Microsoft returned no OneDrive. Check again when a drive is available. |
| Drive changed | Microsoft returned a different drive. The saved connection still points to the original drive. |
| Credential cleanup required | Retry **Check connection** to clean obsolete local credentials, or remove the connection. |
| Removal pending | Local deletion could not finish. Choose **Retry removal**; account access remains disabled. |
| Account storage needs attention | The local record could not be safely read or saved. Follow the storage troubleshooting below. |

**Reconnect** opens the same provider's browser flow or asks for replacement
app credentials for the selected Calendar, Email or Files service. Sign in to
the original account.
Choosing a different account or CalDAV principal is rejected as a replacement; use **Add
account** instead. A failed reconnection preserves the previous saved credential
until a same-identity replacement is verified and securely committed.

If a Google or Microsoft Calendar check cannot read its credential, use the
Calendar card to retry or reauthorize that service. Cancelling the keyring
prompt keeps the previous calendar status. You can still manage other accounts.

Nextcloud app passwords do not use OAuth refresh tokens. A saved credential
remains usable only while the server accepts it. Revocation or server policy
changes can require reconnecting. HyprShelld does not periodically contact the
server just to keep an account status green.

Google and Microsoft account checks renew their identity grant and verify the
same account identity. Calendar, Email and Files checks use their own service
grants and bounded metadata probes. Renewal never adds another service or starts
periodic background work. Revocation, expiration, provider restrictions, or an
interrupted token replacement can require **Reconnect** or service-specific
**Reauthorize**. A saved connection is bound to its original app registration;
a different build's registration cannot silently take it over. Local removal
and service disconnection remain available.

For Microsoft, reconnect with the original account and organization. If your
organization now requires interaction or renewed consent, **Reconnect** returns
you to Microsoft; it cannot override an administrator's restrictions. Replacement
refresh credentials are securely saved before local success is reported.
Deleting an old local credential does not revoke it at Microsoft.

**Connect Files** requires a OneDrive identifier. If Microsoft returns no
drive, retry **Connect Files** later. For an existing connection, use **Check
files** to retry discovery. Older connections that saved permission without
a drive identifier can acquire one this way. Once a drive is identified,
checks and reauthorization must return that same drive. To switch drives,
disconnect Files, then connect it again. This leaves remote files untouched.

Fastmail browser-account checks renew authorization and validate the core session's personal
account ID. Each renewal replaces its refresh credential. If that renewal is
interrupted or cannot be confirmed and saved, **Reconnect** is required: the old
credential is not silently tried again, even when the original problem was a
network outage or cancellation. A successful reconnection keeps the local account
ID; a different personal account cannot replace it. This conservative recovery
does not claim that a remote grant has been revoked.

For Fastmail, **Reauthorize Email** uses the saved connection method. An
IMAP/SMTP connection asks for an app password and works without browser
registration. A JMAP connection opens the browser and follows the same
single-use refresh rule as the core account.

For Dropbox, select **Reauthorize Files**, review access and continue in
your browser with the same Dropbox account. The check verifies the account
identifier and reads root metadata without listing files.

For Proton, choosing **Connect Files** from a Bridge account or **Connect
Email** from a Drive account creates a separate link for the other companion.
Use **Relink Bridge** or **Relink CLI** to update an existing link.

Proton companion checks never create or renew a Proton session. Bridge checks
qualify its fixed executable and version, then authenticate to the exact pinned
local mail endpoints with the saved Bridge credential. Drive checks qualify the
current `proton-drive` executable and version, then ask the existing current-user
CLI session for the saved root's metadata. A changed Bridge certificate is not
trusted automatically, and a different Drive root cannot replace the original
connection. Use the matching **Reconnect** action after correcting the companion,
or remove the local entry before linking another identity.

Calendar credentials do not use OAuth refresh tokens. **Check calendars**
repeats discovery with the saved credential. **Reconnect calendars** replaces an
attached calendar credential only after the same calendar principal is verified;
the original browser-account credential is retained independently. Stored
calendar names and the last check time remain visible offline. They are a saved
inventory, not evidence that events are currently syncing.

For Nextcloud, **Reconnect calendars** uses the account's currently retained app
password. If that credential has been revoked, first **Reconnect** the Nextcloud
account through its browser flow, then reconnect its calendars.

## Remove a local connection

To remove only a registered Calendar authorization, Email or Files, use
**Disconnect** in that service card and
confirm. HyprShelld deletes only that service binding and credentials no longer
referenced by another connection. Other services under the account remain. If
the disconnected service was the only reason for a standards-only local account
entry, that now-empty entry is also removed. Remote mail and files are unchanged.

If another operation is pending, use **Cancel** when offered, or wait for it to
finish safely. Sharing changes and removal cannot be cancelled after acceptance.
Then choose **Remove from this computer** and
confirm. All saved credentials belonging to that connection—including separate
Calendar, Email and Files credentials—and its account record are
deleted. A keyring failure leaves **Removal pending** visible instead of claiming
that deletion succeeded. Removing an account is not cancelled by leaving its page.

For a shared calendar account, synchronization must first acknowledge pause.
If it cannot, removal remains pending rather than claiming that synchronization
has stopped. The managed calendar sources, downloaded events and saved offline
changes are retained, not deleted or moved into expiring trash. Compatible
calendar applications can still access that cache and may allow offline edits
where write access was previously established. Removal does not undo requests
already sent to the provider, guarantee upload of pending edits, or erase event
data. There is no permanent cache-purge action here.

This does not delete your provider account, remote data, browser session, or
provider-side authorization. Revoke that access separately:

- For Nextcloud, open personal **Security → Devices & sessions** settings and
  remove the app credential.
- For Apple, revoke the app-specific password in your Apple Account security
  settings. Disconnecting experimental iCloud Drive forgets only HyprShelld's
  local adapter session; use Apple Account security controls separately for
  remote session review or revocation. For Yahoo and custom CalDAV, delete the
  app credential at the provider or ask the server administrator.
- For Google, review HyprShelld in your Google Account's linked-app connections
  and remove its access. Google's [connection-management help](https://support.google.com/accounts/answer/13533235?hl=en)
  describes the available removal controls.
- For Microsoft work/school accounts, use the
  [My Apps permission controls](https://support.microsoft.com/en-us/accounts-billing/work-school/edit-or-revoke-application-permissions-in-the-my-apps-portal).
  Administrator-granted permissions may require your organization's help. For
  personal Microsoft accounts, review the apps and services connected to your
  Microsoft account. Local removal does not perform either provider-side action.
- For Fastmail, open **Settings → Privacy & Security → Connected apps & API
  tokens → Manage app passwords and access**, select the connected app and choose
  **Remove access**. Fastmail's [connected-app access instructions](https://www.fastmail.help/hc/en-us/articles/15869557281295-Connecting-AI-tools-via-Fastmail-s-MCP-server)
  describe these account controls. Local removal does not perform that remote action.
- For Dropbox, open the connected-app section of Dropbox account security and
  remove HyprShelld. Local removal does not delete remote files or revoke an
  authorization that Dropbox still lists.
- For Proton Mail Bridge, local removal deletes HyprShelld's retained
  Bridge-generated local credential and endpoint record only. Remove the mailbox
  from Bridge or sign Bridge out separately if that is your intent.
- For Proton Drive CLI, local removal deletes only HyprShelld's reference to the
  CLI session. Run the CLI's own logout command and use Proton's account controls
  separately when you want to end or revoke that session.

Do the same if you approved a browser flow but cancelled before HyprShelld saved
it; local cancellation cannot guarantee remote revocation.

## Privacy and troubleshooting

Opening the page reads local account metadata. It does not open your browser,
unlock the keyring, or validate every account online. Only explicit account
actions start those operations. Calendar sharing, scheduled Emaild inbox
checks and scheduled sends can run independently once enabled. No remote avatar is downloaded.

Non-secret metadata is stored in
`$XDG_DATA_HOME/hyprshelld/accounts/accounts.json` (normally
`~/.local/share/hyprshelld/accounts/accounts.json`). Credentials stay in the
keyring. The account service is independent of the visible shell, so stopping
the bar does not remove accounts. It ends with the graphical session.

If the service is unavailable, use **Reload accounts**. A damaged, unsupported
or insecurely accessible metadata file is preserved rather than replaced with
empty defaults. Do not delete the file as a password-reset workaround: doing
so does not remove its keyring items. Restore an intact private metadata file
and restart the account service before retrying. Never include credentials,
authorization URLs, or your metadata file in a public bug report.

Keyring storage protects secrets at rest under the keyring provider's policy.
It is not an application sandbox against malicious programs already running
as your Unix user. Online Accounts also assumes the per-user session bus is
inside that same trust boundary; do not enter credentials while untrusted
same-user software is running.

## Other providers and calendar applications

Only the implemented providers appear in **Add account**. An email address or
an unchecked password is never saved as a successful connection.

- **Proton Calendar:** [Proton Calendar does not support CalDAV](https://proton.me/support/subscribe-to-external-calendar).
  A read-only shared calendar link is not an authenticated two-way calendar
  account. Proton Mail Bridge does not provide this calendar connection; its
  separate Email companion setup is described above. No reviewed bridge
  currently meets HyprShelld's write-integrity, conflict-resolution, credential
  ownership, reconnect and maintained-release gates, so a writable Proton
  Calendar connector is intentionally unsupported rather than simulated. On a
  paid Proton plan, its official [share-with-anyone link](https://proton.me/support/share-calendar-via-link)
  can provide a read-only feed once Calendard has a separately consented
  URL-subscription feature; it must stay visibly read-only and must not be
  presented as an Online Account grant.
- **Generic IMAP/SMTP and WebDAV:** these are independent service connections.
  Successful Calendar discovery never authorizes them, and successful endpoint
  authentication never enables a mail or file consumer.
- **ownCloud:** HyprShelld does not currently offer a branded ownCloud account
  connection. Classic and Infinite Scale deployments have different identity
  and service layouts, so they are not silently treated as Nextcloud. You can
  connect a separately documented HTTPS WebDAV root through **Custom server**;
  that verifies only the root you enter and does not infer an ownCloud identity,
  Calendar, Email, sharing, mount, or synchronization service.
- **Google Drive, Microsoft Files and Dropbox:** these use their native APIs,
  not a fabricated WebDAV endpoint. Experimental iCloud Drive is a separately
  identified rclone adapter, not WebDAV and not an official Apple API. No
  generic WebDAV badge is shown for a provider that does not offer WebDAV.
- **GNOME Calendar and other clients:** saving a HyprShelld connection does not
  enable event sharing. After explicit sharing and successful backend setup,
  compatible applications using the same user's EDS registry can access those
  sources. This is not a guarantee for every sandboxed build or another calendar
  application's independent backend.

No placeholder sign-in buttons or unimplemented sync switches are shown. Email
and Files cards expose connection checks only where the build implements the
adapter and the provider offers a supported standards route.

## Share calendars with applications

1. Select an account with a verified calendar connection. Nextcloud, iCloud,
   Yahoo, Fastmail and compatible custom CalDAV connections can provide calendars.
   Registered Google and Microsoft Calendar access is retained for a native
   provider consumer; the connection is not published to EDS and does not
   enable event sharing.
2. Choose **Enable calendar sharing** and review the disclosure. Sharing downloads
   personal event data and exposes those calendars to compatible applications
   running as your Unix user, including Calendard and EDS-based calendar clients.
3. Choose **Enable sharing**. Wait for the reported result. Saving the preference
   alone does not prove that the backend accepted it, authenticated or uploaded
   pending edits.

Sharing needs a qualified EDS backend with HyprShelld's managed-calendar transport
and pause support. A package version or client library alone is insufficient:
the actual opened calendar backend must report the required capability. A stock
EDS installation can continue serving local calendars, but Settings reports the
backend requirement instead of releasing account credentials to an unqualified
managed source. HyprShelld's normal build does not replace the installed EDS
package automatically. Package maintainers can consult the
[dependency qualification instructions](../packaging/eds/README.md).

Sharing is off by default. **Sharing enabled** means the backend accepted the
active policy, not that every event is downloaded or every change is uploaded.
Unlock the keyring or reconnect calendars when requested. **Retry calendar
sharing** retries setup without inventing a provider sign-in or changing account
identity. A changed calendar binding requires connection verification before
credentials can be used again.

### Pause and retain downloaded calendars

Choose **Pause calendar sharing**, review the retained-data notice, then choose
**Pause sharing**. The account service waits for the exact backend pause
acknowledgement. **Pause not confirmed** means earlier work has not been confirmed
stopped; use **Retry pause** rather than assuming a saved switch stopped network
activity. A request already sent may have modified the provider's calendar.

Downloaded events and saved offline changes stay in EDS. Pausing is not erasure or
a read-only archive: compatible apps can still read cached data, and previously
writable calendars may accept offline edits. Enabling sharing again can upload
those retained changes. Credentials are protected by the system keyring; event
caches are **not** encrypted by that keyring.

To show a shared calendar in a bar clock, select it in that clock’s
[Shared calendars settings](time.md#choose-calendars-for-a-clock).
Each clock starts with no shared calendars selected. Pausing sharing hides
that account’s events from the clock, including downloaded entries.

Closing or disabling Calendard does not change account sharing. This allows
another compatible calendar application to use the same connections without
requiring Calendard to run.
