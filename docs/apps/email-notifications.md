# Choose what a mail alert reveals

[User guide](../index.md) · [Emaild](../emaild.md)

In **Emaild → Preferences → Sync**, select an account with a
check interval, turn on **New mail notifications**, choose a preview and
save. Each account starts with alerts off. Turning off notifications keeps
your schedule. Switching to **Manual** turns off both.

- **Count only** is the default. It hides the account, sender, subject and text.
- **Sender** adds the sender of the newest arrival.
- **Sender and subject** also shows its subject.
- **Sender, subject and message** adds a short plain-text excerpt. If no
  text is cached, Emaild may read the newest arrival during the scheduled
  check. If that fails, the sender and subject are still available.

While a message is open in the focused reader, Emaild leaves it out of
alerts. Opening a message that already has an alert removes it from the
group. Other arrivals can still appear. This leaves the message's read
status alone.

Each scheduled check groups new unread mail from an account's Inbox and
included folders into one alert. A first sync, older pages and manual
refreshes stay quiet. The [notification center](../desktop/notifications.md#read-active-notifications)
shows active alerts for 15 seconds. A connected frame can also show a
banner. Small banners may leave the buttons in the center. Alerts stay out
of notification history. If the service is unavailable, checks continue
without replaying old alerts later.

**Open** goes to the newest remaining unread message, or its folder if it
has left the first page. Finish any open draft or dialog first. **Mark read**
and **Archive** affect the remaining unread messages in that alert only.
Archive requires an unambiguous destination. For one message without an
available Archive action, **Move to Trash** can occupy that button if the
account has a single eligible Trash folder. For groups over 100, open the
mailbox to make changes. If a provider cannot confirm a change, check the
mailbox before trying again. Emaild never automatically retries that change.
Use **×** to dismiss without changing any mail.

Hyprlock hides notifications by default. If you turn off **Hide notifications
on the lock screen** in **Settings → Privacy & security → Lock & Login**, the managed lock screen
can show a read-only preview at the level chosen for the account. Quick
actions require an unlocked desktop.

## Customize a mailbox

Open **Preferences → General → Mailbox options…** and choose an account.
Save or discard your changes before switching accounts.

- Choose **Auto** for a stable account color, select a swatch that follows
  the shell palette, or choose **Custom** and enter a color such as
  `#2675CD`. The color identifies the account in Emaild.
- Choose a **Server folder** to give it a local name. Clear the name to
  show the provider's name again. The original stays in the picker.
  You can edit several folders before saving. Names stay on this device.
- **Mute this folder** silences its new mail alerts and Snooze reminders.
  **Quiet hours** applies to the account. Use local 24-hour times, for
  example `22:30` to `07:00` for an overnight break. Sync and Snooze
  returns continue. Suppressed alerts do not queue up for later.
- **Offline cache** limits how many opened message bodies, link lists
  and attachment inventories to keep. The default is 128 per account. Choose 16, 64, 128, 256
  or 512. Lowering the limit removes older copies when needed. **Clear
  cached messages on save** removes all these copies for the account.
  Confirm the change to apply it. Headers, local drafts, downloaded files
  you saved and messages on the server stay in place.

[Set a refresh interval](email-sync.md) · [Snooze a message](email-snooze.md)
