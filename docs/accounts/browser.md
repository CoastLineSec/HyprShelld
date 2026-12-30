# Sign in with a browser

[User guide](../index.md) · [Online Accounts](../online-accounts.md)

Open **Settings → Apps & accounts → Online Accounts → Add account**.
Keep Settings open and finish sign-in on the same computer. Wait for
verification and saving in Settings after approving access in the browser.

If a provider says sign-in is unavailable in this build, the package needs
a [registered client](../../tools/BUILDING.md#configure-build-and-test).
The standard local recipe doesn't provide Google, Microsoft, Dropbox or
Fastmail registrations. A personal password or client secret won't fix this.

## Add a Nextcloud account

1. Choose **Nextcloud** and enter its HTTPS base address, such as
   `https://cloud.example.org/team/`. Leave out share links and credentials.
2. Select **Continue**, unlock the keyring if prompted and approve the
   connection in Nextcloud.
3. Select the saved account. Choose **Connect calendars**, **Connect files**
   or [Turn on Notes…](notes.md). These reuse the saved app password, which
   may give broader access on the server. [Contacts](contacts.md) and
   [mail](email.md) have separate setup.

If you change networks after the browser opens, keep Settings open.
It retries temporary connection failures for up to 20 minutes from the
start of sign-in. You can cancel while it waits. Each new sign-in or
**Check** starts a fresh HTTPS connection using HTTP/1.1.
If discovery fails, check the server's public address and certificate.

## Add a Google account

Choose **Google → Continue**. Select the account in the browser.
This first step checks identity and email. Grant each service separately.

## Add a Microsoft account

Choose **Microsoft → Continue**. Use the intended personal, work or school
account. Your organization may require administrator approval.

## Fastmail browser account sign-in

Choose **Fastmail → Account sign-in only → Continue**. Fastmail must return
exactly one personal account. Once verified, connect JMAP mail or contacts. For calendars, WebDAV
and Notes, use their separate app-password instructions.

## Authorize a provider service

Open the saved account and select **Connect** on the relevant service
card. Approve access with the **same account and organization**.

| Service | What approval covers |
| --- | --- |
| [Contacts](contacts.md) | Google and Microsoft offer read-only or edit access. Fastmail requests JMAP Contacts. |
| [Email](email.md) | Gmail modify, Graph mail read/write, send and profile, or Fastmail Mail and Submission. |
| [Files](files.md) | Google Drive or OneDrive read/write. You choose separately whether Files can browse it. |
| Calendar | Google or Microsoft read/write permission. Setup checks calendar metadata. These connections don't publish calendars or sync events. |

A provider can restrict individual items even after approval. Use
[Check or reconnect](manage.md) if a service needs renewed permission.

## Connect Dropbox Files

Choose **Dropbox → Files**. Review access to account identity, file metadata
and file contents, including writes. Sign in, then [enable the drive](files.md).
The registered app determines whether access covers an app folder or the
full Dropbox.

## If you closed the browser

Cancel the pending request in Settings and try again. Leaving the account
page cancels unfinished sign-in. If you already approved access online,
check the [provider's connected apps](manage.md#remove-a-local-connection)
to withdraw it.
