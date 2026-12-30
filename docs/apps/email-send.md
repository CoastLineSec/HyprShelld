# Send now or choose a time

[User guide](../index.md) · [Emaild](../emaild.md)

Use [Google sign-in](../accounts/browser.md#add-a-google-account) for Gmail,
[Microsoft sign-in](../accounts/browser.md#add-a-microsoft-account) for Outlook.com
or Microsoft 365, or [Fastmail sign-in](../accounts/browser.md#fastmail-browser-account-sign-in)
for JMAP. These browser sign-ins need a client registration for the provider.
For mail accounts using a password, [connect IMAP and SMTP](../accounts/email.md)
or [Proton Mail Bridge](../accounts/proton.md#connect-proton-mail-bridge).
Enable the account in Emaild and choose **Sync inbox** to load your From
addresses.

1. [Review and queue the message](email-review.md#review-and-queue-a-message). In that
   account's **Outbox**, choose **Review & send…**.
2. Check the **From** address, every **To**, **Cc** and **Bcc** recipient,
   the subject and attachment count. Choose **Cancel** to keep the message
   in the Outbox. To change anything, choose **Return to drafts**.
3. Choose **Send** to start the [Undo Send countdown](#undo-send). If you
   turned off Undo Send, **Send now** starts submission immediately.
   To pick a future time, choose [**Send later…**](#send-later) instead.
   The review is valid for two minutes, including any countdown. If it
   expires, open **Review & send…** again.

Emaild checks the selected From address again before sending. If an alias
was removed or lost verification, sync the Inbox, return the message to
drafts and choose an available address.

After the countdown, you can switch accounts, read and search mail or
save drafts while a message sends. Mail that needs downloading from the
same account waits for the send. While it waits, you can mark, star, move
or undo moves for messages from other accounts, even in a combined mailbox.
If the selection includes the sending account, retry the entire selection
after the send. Leave Emaild open until the send or status check finishes.
Its result appears even if you switch folders.

If a send is stopped, rejected or unconfirmed, a warning names the account.
It stays in the window until that account's Outbox loads and shows the
warning there. You can finish reviewing a scheduled cancellation first.
Check the Outbox and Sent before sending another copy if delivery is uncertain.

## Send later

Emaild schedules delivery on **this computer**. The window can be closed.
Stay signed in to HyprShelld and keep the computer awake and online at the
chosen time. The account needs **Allow Emaild to run in the background** in
**Settings → Apps & accounts → Online Accounts**. You can leave Inbox checks on **Manual**.
Inbox limits for metered networks and battery power do not delay an explicitly
scheduled send.

1. In **Outbox → Review & send…**, check the sender, recipients and message.
   Choose **Send later…**.
2. Enter a future date as **YYYY-MM-DD** and pick a time. The time zone
   starts with your system zone when available. Search by city or region
   and choose a match, or select **UTC**. If a clock change skips or repeats
   that minute, choose a different time.
3. Check the displayed date, time, zone and UTC offset. Choose **Schedule send**.
   The Outbox shows **Scheduled**. Changing your computer’s time zone later
   leaves the delivery instant unchanged.

Choose **Reschedule…** to review the message again and confirm a new time.
The original schedule remains active until the change succeeds. To stop
delivery or edit the message, choose **Cancel schedule…** and confirm.
The message and its attachments return to **Local drafts**. Scheduled sends
skip the Undo Send countdown. Once submission starts you cannot recall it.

If the computer is awake but offline at the scheduled time, Emaild waits
up to one minute for the connection to return. You can still reschedule
or cancel during that minute. If the minute runs out before sending begins,
Emaild holds the message for review.

Emaild restores future schedules after restart. It holds messages missed
while asleep or signed out. A change to account access or the verified
sender can also stop delivery. Check **Outbox** for **Needs review**.
Reschedule or cancel the schedule and review the draft. If a submission
was interrupted, use **Check status** when available before sending another
copy. Emaild never automatically repeats an uncertain submission.

## Undo Send

By default, Emaild waits **10 seconds** after you choose **Send**. During
that time the message stays in the local Outbox. The countdown shows the
provider and time remaining. Choose **Undo** or press **Ctrl+Z** to stop
the send and return the message to **Local drafts**. The From address,
recipients including Bcc, signature, reply details and attachments stay with it.

Open **Preferences → General → Undo Send**, choose **5**, **10**, **20** or
**30 seconds**, or **Off**, then choose **Save**. This applies to all accounts
in Emaild. The provider receives the submission only after the countdown ends.
Once submission starts, Emaild cannot recall the message.

Keep the Outbox open during the countdown. To leave early, use **Undo**.
If the app or mail service stops during the countdown, reopen the Outbox
and review the queued message again. If the app could not confirm a return
to drafts, check both **Local drafts** and **Outbox**. A failed return
does not restart the send.

[Check a delivery issue](email-outbox.md) · [What each provider saves](email-providers.md)
