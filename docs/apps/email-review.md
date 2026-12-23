# Check a message before sending

[User guide](../index.md) · [Emaild](../emaild.md)

## Review and queue a message

The Outbox holds reviewed messages on this device.
Moving a message there never contacts a recipient, uploads a draft or puts a
copy in Sent.

1. Open a draft and choose **Review message** (**Review** in small windows)
   or press **Ctrl+Enter**. Emaild waits for edits and attachments to finish
   saving, then checks that saved version.
2. Check **From**, **To**, **Cc** and **Bcc**. At least one recipient is
   required. A message with only Bcc recipients is valid. Complete unfinished
   addresses and remove duplicates across all three fields. If no verified
   From address is available, save the draft and choose **Sync inbox**.
3. Check the subject, text and the names and sizes of the attached copies.
   The review flags an empty subject or body and shortens long previews.
   Choose **Back to draft** or press **Escape** to read or change the draft.
4. Choose **Move to Outbox** to confirm. Emaild checks the same saved version
   again. A repeated request for that version keeps one entry. The draft
   leaves **Local drafts** and stays in this account’s **Outbox** after restart.

## Missing attachment reminders

When you review a draft with no files, Emaild checks the saved subject and
message text on this device for English phrases such as “I’ve attached the
report” or “See the attachment.” It skips reply and forward subject lines,
quoted messages, Emaild signatures and signatures below a `--` separator.
Unmarked pasted text can still trigger a reminder.

- Choose **Attach files** to return to the draft and open the file picker.
  After adding files, review the updated draft again.
- Choose **Continue without attachments** to dismiss the reminder for this
  review. You still choose **Move to Outbox** and confirm sending separately.

Reminders are on by default for all accounts. To turn them off, open
**Preferences → General**, turn off **Missing attachment reminders** and
choose **Save**.

[Send now or choose a time](email-send.md) · [Check the Outbox](email-outbox.md)

## What Emaild prepares

For a verified sender, **Move to Outbox** builds a
standard MIME message locally. Emaild includes the From address, visible
recipients, subject, plain text, any formatting you applied and attached
copies. A reply keeps the
original conversation identifiers when available. Forwarding starts a new
conversation.

Emaild keeps Bcc addresses in a separate delivery list during preparation.
A Bcc-only message shows **undisclosed-recipients**
in To. Check the message text, quoted material and files for addresses
you may have included yourself.

The Outbox saves a fingerprint of the prepared message and recipient list.
**Recheck** rebuilds the same version with the same date and message ID.
If the content or recipients have changed, return the message to drafts
and review it again. Messages queued before this feature remain local.
To prepare one, choose **Return to drafts**, select a verified From address,
review it and move it back to the Outbox. You can save a local draft while
your sending address is unavailable.
