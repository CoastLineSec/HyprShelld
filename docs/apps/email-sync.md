# Set up automatic inbox checks

[User guide](../index.md) · [Emaild](../emaild.md)

1. Go to **Settings → Apps & accounts → Online Accounts**. Choose the account’s
   **Email** card, then **Allow Emaild to run in the background**. This also
   lets the computer deliver [scheduled messages](email-send.md#send-later).
2. In **Emaild → Preferences → Sync**, select the account. Choose **Check mail**
   every 5, 15, 30 or 60 minutes and save. The default is **Manual**.
3. For alerts, [turn on notifications](email-notifications.md) separately.

## When mail refreshes

With a schedule, Emaild can check mail while the window is closed and after
you sign in to HyprShelld. The first check starts shortly after the account is
eligible. It refreshes Inbox headers and folders you included in All Inboxes.
Checks only fetch headers unless you choose message text in notification
previews. They leave attachments on demand and never send messages, mark
mail as read or verify sending addresses. Use **Sync inbox** for sender
verification.

Accounts take turns. Each folder gets its first page before a busy folder
fetches more new mail. Opening a message, sending or loading older mail
takes priority at the next page boundary. If a message or attachment is
waiting for its account to finish sending, other accounts keep checking.
The waiting download goes first when the send finishes.
Waiting time does not count
toward a check’s one minute of work. An interrupted automatic check
resumes after a short pause when conditions permit. Alerts group unread arrivals from
the pages already saved, even if the network drops or the computer sleeps.

If two checks overlap, **Syncing headers…** lasts until the first pages
and any **Load older** request finish. **Sync needs attention** then tells
you a check failed, even if another folder finished or a send succeeded.
Retry the failed check. Starting a fresh check after all checks on that
account end clears the previous results.

After fetching new IMAP mail, Emaild checks read status, stars and other
flags on saved messages, including snoozed mail. This includes the first
check after a new sign-in confirms the same mailbox. A manual check covers
the folder in batches, even if you start it during an automatic check.
Automatic checks cover up to 200 saved messages per folder. They include
the newest 50 and rotate through older mail, starting with the most recent.
If a folder’s flag refresh fails, the saved batch stays intact. Emaild
continues with the other folders and retries the missed batch on a later
check. Going offline, a sign-in or certificate failure, or reaching the
time limit stops the remaining refreshes.

- Automatic checks wait for an unmetered connection. Enable **Allow metered or
  unknown networks** for an account if it can use mobile data or the network
  service cannot report cost. This includes systemd-networkd without
  NetworkManager.
- On battery, intervals double. You can also pause that account completely
  on battery. Checks pause during sleep, in Power Saver, and when the battery
  reports a low charge or reaches 20%. Emaild resumes with one overdue check
  per account when conditions allow. Manual checks remain available.
- The panel shows the current state and the latest successful Inbox check
  for this session. The first check of a folder establishes a baseline.
  Subsequent checks count newly observed unread messages in the refreshed
  pages. The count is separate from total unread mail. Older pages do not
  generate arrivals. Emaild uses provider IDs or Message-ID to avoid counting
  recent copies across folders. A server that changes identifiers can make a
  moved message look new.
- Temporary failures retry after one minute, then two, four and so on, up
  to an hour. On battery the delay doubles up to the same limit. If a check
  needs attention, review the account in Online Accounts, fix the connection
  and try **Sync inbox**. A successful Inbox refresh resets the retry delay.

If an IMAP server rolls back after a restore, Emaild resumes from the
position confirmed when it opens the folder. Cached messages above the
restored range, including their text and snoozes, are removed. A lower
change counter alone does not remove mail.

Choose **Manual** and save to stop automatic checks. Pausing an account,
revoking background access or replacing the connection clears its schedule.
After restoring access, choose the interval again.
