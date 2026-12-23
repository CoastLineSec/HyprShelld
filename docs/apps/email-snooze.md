# Snooze mail and group conversations

[User guide](../index.md) · [Emaild](../emaild.md)

## Snooze a message

Use **Snooze** to set aside a message in an Inbox or a folder you
[include in All Inboxes](email-inbox.md#include-an-alias-folder). Other mail apps and
devices still show it in the same folder. Its read status and star stay
unchanged. You can still find the message in a search of synced mail.

1. Choose the clock beside an Inbox message or **Snooze…** in the reader.
   With a message focused, you can also press **Ctrl+Alt+S**.
2. Enter the date as **YYYY-MM-DD** and choose a time. Select a different
   time zone if needed. Check the displayed UTC offset and choose **Snooze**.
   A skipped or repeated minute during a clock change requires another time.
3. Open **Snoozed** in the sidebar to see messages from all enabled accounts
   and their return times in your local time zone. Choose **Reschedule…**
   to change a time or **Return now** to put a message back immediately.

Snooze affects the chosen message. New replies can still arrive. While it
is snoozed, the message stays out of its local Inbox views and unread counts.
At the chosen time it reappears in its original date order, even offline.
If the computer was asleep or Emaild was stopped, due messages return when
Emaild runs again. A message removed from the source folder or moved to
Junk during sync loses its reminder.

For a desktop reminder, enable [new mail notifications](email-notifications.md)
for the account. Emaild groups messages returning together into one temporary
count, even if your new mail previews show message text. Reminders follow the
shell’s lock screen settings and stay out of notification history. Returning
a message early is silent. With alerts off, messages still return locally.

## Read conversations

In **Preferences → General → Group messages by conversation**, turn grouping
on or off for each account and choose **Save**. New accounts start with
grouping on. This works with manual sync as well as scheduled checks.

A conversation shows the participants, latest subject, message count and
unread count. Comfortable density also shows a short preview when the newest
message's plain text is already saved on this device. Expanding a conversation
doesn't download bodies or mark messages read.

- Click the summary or press **Right** to expand it. Press **Right** again to
  enter the list. Choose a message with **Up** or **Down** and press **Enter**
  to open it. **Left** collapses the conversation.
- Messages appear newest first, with the folder beside each entry. To include
  replies you sent, sync **All Sent** or the account's Sent folder. A reply
  from Sent remains in Sent when you open it from Inbox.
- Use the reader controls for one message. To act on a conversation, expand it
  and choose **Select all** beside its count, or press **Ctrl+Space** on its
  expanded summary. Check the selection and choose an action from the toolbar.
  The selection can include messages from several folders. Collapsing the
  conversation clears its messages from the selection.
- Only synced messages are available. When Emaild labels a group **Partial**,
  select messages individually. A page can include up to 100 related headers
  in addition to its ordinary rows. The selection limit is 100 messages.

Emaild keeps accounts separate, even in **All Inboxes**. It uses provider
conversation identifiers or links between message headers. A matching subject
alone never joins messages. Missing or ambiguous links can leave replies
separate. Refresh older cached headers to pick up newly available identifiers.
Junk, Trash and Drafts stay separate. Search always lists individual matches.

[Choose the reader layout](email-reading.md#change-the-window-layout)
