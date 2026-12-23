# Write and format a message

[User guide](../index.md) · [Emaild](../emaild.md)

## Write a local draft

1. Choose **New message** (**New** in a narrow window) or press **Ctrl+N**.
   An account mailbox uses that account. From a combined mailbox with several
   eligible accounts, choose an account and select **Compose**. You can also
   open an account’s **Local drafts** and select **New draft**.
2. Enter any recipients, a subject and your message. Use **Cc / Bcc** to show
   the extra recipient fields. You can leave fields empty and finish later.
3. Look for **Saved locally**. Emaild starts an autosave about 650 milliseconds
   after the first change, even if you continue typing. Press **Ctrl+S** to
   save immediately and keep writing.
4. Choose **Save and close** or press **Escape** to return to the list.
   Closing the window also waits for pending edits to save. An untouched
   blank draft leaves no entry.

Choose a draft to reopen it. **Discard** asks for confirmation and removes
the draft and its local revision history. Choose **Cancel** to continue editing.

Drafts stay on this device under the selected account. Recipient fields can
contain unfinished addresses. Saving a draft never contacts recipients or
uploads the message to your account.

## Format message text

Select text in the message, then choose **Aa** beside the subject. Use
**Bold** (**Ctrl+B**), **Italic** (**Ctrl+I**) or **Underline** (**Ctrl+U**).
Choose a style again to remove it. **Clear formatting** resets the selection.
With no text selected, **Clear all formatting** resets the whole message.

The editor accepts plain text when you paste. Emaild saves the styles you
apply with the draft and keeps them when you duplicate it. A formatted message
includes both a plain-text version and a formatted version. Templates and
editable copies of imported messages use plain text.

A draft can hold up to 256 styled ranges. If the formatted version exceeds
512 KiB, shorten the message or clear formatting to keep writing in plain text.

[Add recipients](email-recipients.md) · [Attach files](email-attachments.md) · [Save a template or check spelling](email-templates.md)

## Open an email link

Choose Emaild as the email link handler in your desktop or browser to open
`mailto:` links. Installing Emaild leaves your existing choice alone. To try
a link without changing your default, run

```sh
hyprshelld-email 'mailto:alex+print@example.test?subject=Print%20workshop&body=Hello%21'
```

1. Check **To**, **Cc**, the subject and the plain-text message in
   **Review email link**. Select the account and From address you want.
   If no mail account is enabled, open **Online Accounts** to enable one.
2. Choose **Cancel** or press **Escape** to leave without saving anything.
   **Create draft** opens the editor. Prefilled drafts autosave locally.
   An empty `mailto:` opens a blank draft after review.
3. Edit the message and check any signature added for your From address.
   You can save without a verified sender. To send, choose a verified address
   and [review the message in the Outbox](email-review.md#review-and-queue-a-message).

Finish an open draft, preview or other dialog before opening another link.
Emaild never replaces an open draft, queues a message or sends mail just
because you opened a link.

Links can supply comma-separated addresses in the path or `to`, plus `cc`,
`subject` and `body`. Use UTF-8 percent encoding, including `%20` for a
space and `%0D%0A` for a line break in the body. A plus sign stays a plus
sign. Emaild rejects malformed links, repeated fields, duplicate recipients,
links over 64 KiB and other fields including Bcc, From and attachments.
Avoid putting secrets in links. The originating app and command line may
retain the link.

[Find or recover drafts](email-drafts.md) · [Review before sending](email-review.md)
