# Manage Emaild access

[User guide](../index.md) · [Emaild](../emaild.md)

Choose **Manage Online Accounts** from Emaild. Under **Email**, each
connection has a separate **Enable in Emaild** switch. Replacing a connection
or changing its credentials can require renewed access.

## What stays on this device

| Action | Where it happens |
| --- | --- |
| Search, Smart Mailboxes, Snooze, custom colors and folder names | In Emaild on this device. Other mail applications keep their own views. |
| Write, format, autosave and duplicate drafts | In the selected local account. Other devices do not see these drafts. |
| Read messages and preview attachments | Emaild fetches missing content on request. Web images stay blocked. A link requires separate review before opening a browser. |
| Mark, move, archive or report junk | At the provider when it grants access. Check any failed items before trying again. |
| Send later | This computer holds the message. Background delivery depends on the account and this computer being ready. |

## Pause or remove one account

| Choose | Result |
| --- | --- |
| **Pause Emaild** | Stops new access and keeps local work. Wait for confirmation. If the pause fails, use **Retry pause** before disconnecting. |
| **Remove from Emaild** | Pauses access first, then removes Emaild access. An empty profile or one with only cached mail is deleted. Profiles with drafts, templates or queued work stay local without account access. |
| **Disconnect** | Removes the Email connection and its dedicated credentials from Online Accounts. Remove it from Emaild first. |

These choices leave mail at the provider intact. Already submitted messages
may still be delivered. [Check your Outbox](email-outbox.md) before pausing.

After you resume or sign in again, the first successful check for the
same mailbox restores local folder names, muted folders, All Inboxes
choices and snoozes. Signatures and the default From address return
after Emaild verifies the sending addresses again. Check intervals and
notifications need to be set again. Review queued and scheduled mail
before sending.

Signing in to a different mailbox on the same profile keeps that profile’s
drafts, templates and general mailbox preferences. It clears the previous
mailbox’s folder choices, snoozes and sender settings after a successful
check. Profiles from an earlier installation need one successful check
before Emaild can recognize the mailbox after a new sign-in.

## Turn off the whole app

In **Settings → Apps & accounts → Components → Shell Applications**, turn off
**Emaild**. This keeps local data and connected accounts. When you enable
the app again, scheduled checks can resume for accounts with access.

## If Emaild is unavailable

- Try **Reload status**. Check `hyprshelld-emaild.service` and the HyprShelld
  configuration service. For one failed connection, unlock the keyring and
  review that account in Online Accounts.
- Keep Emaild’s data directory intact. It can contain unsent mail. Each
  account has a private database. Treat the local mail as unencrypted.
- **Enabled for Emaild** confirms the saved choice. Open Emaild to check
  its current status.
