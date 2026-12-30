# Check delivery with your provider

[User guide](../index.md) · [Emaild](../emaild.md)

If the connection drops, [check the Outbox](email-outbox.md) before
sending anything again. Look up the account type below to see where
copies or blind addresses may remain.

## Send with Gmail

Emaild looks for the original message in the sending account. When a single
parent matches the reply headers and subject, Emaild uses that Gmail
conversation. Otherwise Gmail chooses how to group the message. Changing
the subject can start a new conversation.

[Gmail sends to recipients in the message headers](https://developers.google.com/workspace/gmail/api/reference/rest/v1/users.messages/send).
Emaild adds the Bcc addresses to a private copy for this upload. Gmail may
retain them in your own Sent copy. The Outbox list, synced message summaries
and draft exports omit Bcc. The encoded message, including attachments and
the private header, must fit within 35 MiB.

If the connection breaks after you confirm, choose **Check status**.
Emaild looks in Sent for the matching message and sender. If Gmail has
yet to index the message, check again later. Emaild keeps the local copy
and blocks resending while the result is uncertain.

## Send with Microsoft

For Outlook.com and Microsoft 365, Emaild uses the signed-in mailbox's
primary address. Shared mailboxes, delegates and additional aliases are
unavailable. If the address is missing, choose **Reauthorize Email** in
Online Accounts, allow profile access and choose **Sync inbox** again.
An older connection can still read mail while you decide.

When submission starts, Emaild creates a draft on Microsoft’s server. Replies
use the original Outlook conversation when the sending account has a
single matching message and subject. Otherwise Emaild keeps the reply
headers and lets Outlook group the conversation. Emaild checks the sender
and the To, Cc and Bcc lists on the server draft before submitting it.
Microsoft may retain blind addresses in your Drafts and Sent Items folders.

If sending stops, check the Outbox first. An unsent copy can remain in
Microsoft Drafts. Avoid sending that copy separately. **Check status** looks
for the exact message in Sent Items without sending it again. An accepted
message may take time to appear. If the result stays uncertain, check
Outlook before creating another message.

## Send with Fastmail

For an app-password connection, follow [Send with SMTP](#send-with-smtp).
With Fastmail JMAP, Emaild prepares the message and attachments in the
account's Drafts folder. It supplies blind recipients separately to Fastmail.
The message in Sent omits Bcc. If a send fails after upload, a copy can remain
in Fastmail's Drafts folder. Check the Outbox before sending from another app.

## Send with SMTP

**Sync inbox** checks the outgoing login in Online Accounts. It must be a
full email address. Emaild offers only this address, even if you receive
mail at several aliases. If it is missing, check the outgoing login and
app password, then sync again. For **Proton Mail Bridge**, keep Bridge running.

Emaild authenticates again before sending. The server must support implicit
TLS or mandatory STARTTLS and password authentication using PLAIN or LOGIN.
Emaild sends blind recipients separately from the message. The copy it
saves in Sent omits Bcc. On slow connections, Emaild gives the message
time to leave this computer before starting the wait for acceptance.

Your IMAP server must identify one selectable Sent folder using the `\Sent`
attribute. Emaild checks it for the matching message ID and sender. After
the SMTP server confirms acceptance, Emaild saves one copy marked as read
if the server has not filed one. With Bridge, Proton files the copy.

If the Outbox still shows **Accepted** or **Status unknown**, choose
**Check status**. This never resends the message. It always looks for
the copy first. For an accepted message, Emaild can try filing again
after an empty search if the server expressly refused the copy or the
upload stopped before the final byte reached the connection. This includes
a disconnect while waiting for permission to start the upload. Waiting
for another account to connect does not use up the filing time. If there
is too little time left on the current sign-in, try **Check status** again.

Large copies get up to four minutes for upload, the server's response
and verification together. If the answer is lost, **Check status** only
looks for the copy.

If the SMTP reply was lost or the copy might already have arrived,
Emaild only searches. If it cannot identify the Sent folder or verify
the copy, the entry stays in the Outbox. Check your account before
composing another copy.

## After sending

Once Emaild syncs the exact accepted copy into **Sent** and **All Sent**,
it clears the local Outbox entry. Acceptance means the provider took
responsibility for sending. A recipient's server may still reject the message
later. Check your Inbox for delivery notices.

Queued mail stays local until you confirm a send or an approved schedule
comes due. If Emaild closes during submission,
reopen the Outbox to check the result before trying to send another copy.
