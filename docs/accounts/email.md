# Connect a mailbox

[User guide](../index.md) · [Online Accounts](../online-accounts.md) · [Emaild](../emaild.md)

Open **Settings → Apps & accounts → Online Accounts**. Connect the mailbox
first, then enable Emaild. A connection check doesn't send a test message
or start downloading mail.

## Gmail, Outlook, Microsoft 365 or Fastmail JMAP

[Sign in with the provider](browser.md), select the saved account and
choose **Connect Email**. Approve access in the browser with the same
account. For an older Microsoft connection missing profile access, choose
**Reauthorize Email**, then **Sync inbox** to verify the sending address.

## IMAP and SMTP

1. Choose **Add account → provider → Email**. For a saved Nextcloud account,
   open its Email card and choose **Connect email**.
2. Enter the mailbox login and dedicated app password. iCloud, Yahoo,
   Fastmail and mailbox.org have fixed endpoints. For Nextcloud, Synology
   or a custom server, enter the actual IMAP and SMTP hosts, ports and
   transport modes from the mailbox provider. A webmail address or
   QuickConnect label won't work.
3. Use implicit TLS or mandatory STARTTLS for both servers. Enter a separate
   outgoing login and password if needed. For [SMTP sending](../emaild.md#send-with-smtp),
   the outgoing login must be a full email address accepted by the server.
4. Connect and wait for both checks. A successful login doesn't guarantee
   delivery or verify every alias.

For Proton, [connect Bridge](proton.md#connect-proton-mail-bridge).

## Start reading

1. On the Email card, choose **Enable in Emaild**. This creates a local
   profile. To start loading folders and headers, open Emaild and choose
   **Sync inbox**. [Include alias folders](../apps/email-inbox.md).
2. To check for mail or deliver scheduled messages with the window closed,
   allow background operation. Choose [inbox schedules](../apps/email-sync.md)
   and [notifications](../apps/email-notifications.md) separately.

Use **Check email** for a connection problem. **Reconnect email** checks
a replacement before saving. Save local work before [disconnecting](manage.md).
Disabling the Emaild component keeps its profiles and account grants.
