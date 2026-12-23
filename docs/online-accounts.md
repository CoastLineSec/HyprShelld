# Online Accounts

[User guide](index.md) · [Applications](applications.md) · [Check or remove a connection](accounts/manage.md)

Open **Settings → Apps & accounts → Online Accounts**. Choose **Add account**,
select a provider and review the service you want. Each app has its own access
controls. You can connect more than one account.

## Before connecting

Use one unlocked, persistent Secret Service keyring, such as GNOME Keyring
or platformd-secretd. Browser sign-in needs a default browser. Google,
Microsoft, Fastmail browser sign-in and Dropbox also need a
[configured build](accounts/browser.md). You don't need a HyprShelld account.

<a name="add-a-nextcloud-account"></a>
<a name="add-a-google-account"></a>
<a name="add-a-microsoft-account"></a>
<a name="fastmail-browser-account-sign-in"></a>
<a name="authorize-a-provider-service"></a>
<a name="connect-dropbox-files"></a>
<a name="connect-proton-mail-bridge"></a>
<a name="link-proton-drive-cli"></a>
<a name="connect-experimental-icloud-drive"></a>

| Provider | Where to start |
| --- | --- |
| [Nextcloud](accounts/browser.md#add-a-nextcloud-account) | Calendars, Contacts, Notes and Files. Mail needs the actual mailbox server. |
| [Google or Microsoft](accounts/browser.md#authorize-a-provider-service) | Mail, Contacts and Drive or OneDrive. Calendar authorization alone won't sync events. |
| [Fastmail](accounts/browser.md#fastmail-browser-account-sign-in) | Browser access for mail or contacts. App passwords for IMAP, Notes, calendars, CardDAV or Files. |
| Apple | [iCloud Calendar](accounts/calendars.md), mail and contacts. [Experimental Drive](accounts/icloud.md) checks the session only. |
| Yahoo | Calendar and mail. |
| mailbox.org, Synology or custom server | [Email](accounts/email.md), [address books](accounts/contacts.md) or [WebDAV](accounts/files.md) where available. Use Custom CalDAV for a supported calendar endpoint. |
| [Dropbox](accounts/browser.md#connect-dropbox-files) | Files only. |
| [Proton](accounts/proton.md) | Mail through Bridge. The Drive CLI link checks the session and root only. |

## What applications can use today

### Connect Email

[Connect your mailbox](accounts/email.md), choose **Enable in Emaild** and
select **Sync inbox** in [Emaild](emaild.md). Emaild loads formatted mail on demand with a plain-text fallback.
Remote content stays blocked. You can [download and save received attachments](emaild.md#download-received-attachments).

Browser-connected Gmail, Microsoft and Fastmail JMAP accounts can
[send a confirmed message](emaild.md#send-a-message).
[Microsoft sending](emaild.md#send-with-microsoft) needs profile access (`User.Read`).
For an IMAP account or Proton Mail Bridge, see [Send with SMTP](emaild.md#send-with-smtp).

### Show a drive in Files

<a name="connect-files-over-webdav"></a>

Enable **Show in Files** separately for each supported drive.
[Open a drive](accounts/files.md) to browse it. Turn off **Show in Files** to withdraw access.
Searchd does not index cloud account metadata or content merely because you connect a drive.

### Connect an address book

<a name="carddav-settings"></a>

[Pick the address books to sync](accounts/contacts.md). Sharing suggestions with Emaild needs separate approval.

### Share calendars with applications

<a name="connect-apple-yahoo-fastmail-or-custom-calendars"></a>
<a name="pause-and-retain-downloaded-calendars"></a>

[Connect CalDAV and enable sharing](accounts/calendars.md) for Calendard and compatible calendar apps.

### Keep notes online

<a name="turn-on-nextcloud-notes"></a>
<a name="turn-on-fastmail-notes"></a>

[Sync Nextcloud Notes or open Fastmail originals](accounts/notes.md) in Notepadd. Scratch Pad stays local.

## Check or reconnect

<a name="remove-a-local-connection"></a>
<a name="privacy-and-troubleshooting"></a>

[Understand a status message](accounts/manage.md) ·
[Disconnect a service or remove an account](accounts/manage.md#remove-a-local-connection)
