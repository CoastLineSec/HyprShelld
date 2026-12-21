# Emaild

[User guide](index.md) · [Components](components.md) · [Online Accounts](online-accounts.md)

Emaild is HyprShelld's optional email application. It opens in its own window,
follows the desktop's colors and typography, and keeps account access separate
from the application itself. Connecting Email in Online Accounts does not give
Emaild access until you explicitly enable that account for Emaild.

## What stays on this device

| Action | Where it happens |
| --- | --- |
| Search, Smart Mailboxes, Snooze, custom colors and folder names | In Emaild on this device. Other mail applications keep their own views. |
| Write, format, autosave and duplicate drafts | In the selected local account. Other devices do not see these drafts. |
| Read messages and preview attachments | Emaild fetches missing content on request. Web images stay blocked. A link requires separate review before opening a browser. |
| Mark, move, archive or report junk | At the provider when it grants access. Check any failed items before trying again. |
| Send later | This computer holds the message. Background delivery depends on the account and this computer being ready. |

The [provider comparison](../tools/reference/emaild-requirement-coverage.md#adapter-operation-matrix)
lists the available operations and the live tests still required for each connection.

## Open Emaild

Enable **Emaild** under **Settings → Components → Shell Applications**, then
open it from Searchd, your application menu, or a terminal:

```sh
hyprshelld-email
```

On first launch, choose **Open Online Accounts** to set up an account. If
Emaild cannot read your local account information, it shows an error and
offers **Reload status**. Reloading checks the local service.

After setup, select an enabled account to sync its Inbox or open **Local drafts**. Paused accounts
and accounts with a storage problem show their status instead. In a narrow
window, use **Back** to return to the account list. Choose **Manage Online
Accounts** there to change access or pause an account.

## Give an account access

Email connection and Emaild access are two separate decisions:

1. Open **Settings → Online Accounts** and connect Email for a supported
   provider. The connection check authenticates only the bounded provider or
   mail endpoints described in [Connect Email](online-accounts.md#connect-email).
2. Open that account's **Email** card and choose **Enable in Emaild**.
3. Use **Allow Emaild to run in the background** to choose whether that
   account may refresh mail and deliver messages you [schedule](#send-later)
   while the Emaild window is closed. Closing the application cancels
   foreground-only refreshes. This option
   leaves the refresh interval on **Manual** until you set a schedule.

The saved activation is bound to that exact account connection and credential
generation. The window receives a non-secret profile description. During
a refresh, Online Accounts lends the engine the incoming password or a
provider access token over a private channel. The engine never saves these
credentials in the mailbox database.

## Schedule inbox checks

In **Emaild → Preferences → Sync**, select an account, choose
**Check mail** every 5, 15, 30 or 60 minutes, then save. Each account starts
on **Manual**, including accounts that already allowed background access.
If the interval is unavailable, use **Open Online Accounts** to grant access
or **Retry** to read the saved settings again.

With a schedule, Emaild can check mail while the window is closed and after
you sign in to HyprShelld. The first check starts shortly after the account is
eligible. It refreshes Inbox headers and folders you included in All Inboxes.
Checks only fetch headers unless you choose message text in notification
previews. They leave attachments on demand and never send messages, mark
mail as read or verify sending addresses. Use **Sync inbox** for sender
verification.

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

Choose **Manual** and save to stop automatic checks. Pausing an account,
revoking background access or replacing the connection clears its schedule.
After restoring access, choose the interval again.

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

## New mail notifications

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
refreshes stay quiet. The [notification center](bar.md#read-active-notifications)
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
on the lock screen** in **Settings → Lock & Login**, the managed lock screen
can show a read-only preview at the level chosen for the account. Quick
actions require an unlocked desktop.

## Check your inbox

Press **F5** to use the current toolbar refresh action. In a mailbox this
checks the selected folder or combined view. When the toolbar shows a local
reload action, it refreshes the local status instead.

Choose **All Inboxes** and **Sync all** to discover each enabled account's
folders and load its Inbox headers. **All Sent**, **All Trash** and **All Junk**
each have a **Sync all** action. Each combined list shows the account and folder
alongside the message. Switching lists reads the saved headers on this device.

To check one account, choose **Sync inbox**. Choose a folder under that
account and use **Sync folder** to load just that folder. The server's
Drafts folder stays separate from **Local drafts**.

- **Fastmail** works with a browser-authorized JMAP account or an IMAP app
  password. **iCloud** uses IMAP with an app-specific password.
- **Gmail** shows labels and **Microsoft** shows Graph Mail folders. Browser
  sign-in requires the corresponding provider registration in Online Accounts.
- Other connected **IMAP/SMTP** accounts use IMAP for reading. For **Proton
  Mail Bridge**, keep Bridge running while you sync.

### Protect Fastmail notes

[Fastmail Notes](https://www.fastmail.help/hc/en-us/articles/360058753194-Troubleshooting-notes)
can appear as mail in other clients. Moving a note to Trash or another
mailbox can make it disappear in Fastmail and Apple Notes.

Emaild skips the Fastmail **Notes** folder and its subfolders during sync.
On Fastmail profiles, older cached folders under **Notes** become
unavailable after upgrade. Renaming a folder locally doesn't change
this protection. **MailNotes** and ordinary mail with “Notes” in the
subject remain usable. Use Fastmail or Apple Notes to manage your notes.

For Fastmail JMAP, Emaild checks all current mailbox memberships before
moving mail, undoing a move or changing flags. If any membership belongs
to Notes or cannot be identified, Emaild leaves that message alone.
Other messages in a bulk action can still change. An older copy under a
second label may remain visible offline until that folder refreshes.

For IMAP, Emaild checks the current server folders before acting. It
recognizes the **Notes** path on `imap.fastmail.com` and the `\XNotes` flag
on servers that advertise it. A note previously moved to an ordinary mail
folder by another app may look like regular mail. Check Fastmail before
moving or deleting such a message.

### Include an alias folder

If you route an alias to its own folder, select that folder and turn on
**Include in All Inboxes**. Then use **Sync all** in **All Inboxes**. Repeat for
each folder you want to include. Your choices are saved on this device.
Turning the option off keeps the original folder and its mail intact.

If several addresses share one Inbox, check the visible recipients on the
message. Emaild cannot reliably tell which alias received a message when
the provider omits that address, for example after blind copying or forwarding.
Emaild leaves your delivery rules alone.

### Find older mail

**Newer** and **Older** move through saved pages of up to 100 headers.
**Load older** requests another batch from the server
when there is more to fetch. Each request covers up to 50 headers per folder.
If a busy account returns messages newer than ones already listed from a
quieter account, Emaild reopens the affected page in date order.
Missing IMAP identifiers can leave gaps. A manual Gmail, Graph or JMAP refresh
starts a new page sequence for that folder. Scheduled checks keep older cached
pages when refreshing the latest headers. If a burst of mail fills the whole
new page, use **Load older** to fill any gap. Server counts can include
messages you have yet to load.

If a refresh fails, the last saved page for the folder stays available.
Check the Email connection in Online Accounts and try the sync again.

## Snooze a message

Use **Snooze** to set aside a message in an Inbox or a folder you
[include in All Inboxes](#include-an-alias-folder). Other mail apps and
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

For a desktop reminder, enable [new mail notifications](#new-mail-notifications)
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

## Search synced mail

Press **Ctrl+F** in a mailbox, type a word or phrase and press **Enter**.
Search starts across all enabled accounts, including messages on other pages
and in other folders. The newest results appear first. The account and folder
appear under each subject, with matching text highlighted.

Choose **Filters…** to narrow the search. You can leave the main field blank
and use one or more filters on their own. For example, to find an unread
invoice, choose the account, enter the vendor under **From**, enter
`invoice` under **Subject** and check **Unread**.

- Select an account to choose one of its folders. **All folders** includes
  synced mail outside the Inbox, including Sent and Trash.
- **From**, **To or Cc** and **Subject** match parts of a name, address or
  subject. Text matches ignore case. Punctuation is literal. Each additional
  filter narrows the results.
- **Doesn’t contain** skips messages with that phrase. For example, use
  `invoice` under **Contains** and `paid in full` under **Doesn’t contain**.
  You can also use the exclusion alone or save it in a Smart Mailbox.
  It only checks headers and any included cached text. Unopened messages
  can still appear until Emaild has their text.
- **Received from** and **Through** include both dates in your local time
  zone. Use `YYYY-MM-DD`. You can leave either date blank.
- **Unread**, **Starred** and **Has attachments** use the information saved
  on this device. A message whose attachments have never been checked can
  be missing from attachment results.
- **Include cached message text** also checks the readable text saved when
  you opened a message. Turn it off to limit matches to headers. Emaild
  keeps up to 128 offline copies per account by default. Search skips attachment
  contents and locally composed drafts. [Find drafts separately](#find-and-organize-drafts).

Search stays on this device. It never requests missing messages from the
provider. If mail is missing, leave search, sync the folder or use
**Load older**, then search again. Selecting a result opens the original
message and may download it. When a message no longer matches after a
change, it leaves the results.

Press **Down** to reach the list. Use **Up** and **Down** to move,
**Enter** to open and **Newer** or **Older** to page through results.
**Escape** in the field or list, **Stop** while searching, or **Done**
returns to the mailbox.

### Save a Smart Mailbox

1. Open **Filters…** and choose criteria. For example, select an account,
   enter a sender and check **Unread**.
2. Check **Save as a Smart Mailbox**, give it a unique name and choose **Save**.
3. Select the name under **Smart Mailboxes** to see current matches.
   Syncing mail or changing a matching message can change this list.
4. Use the pencil beside the name to change its name or filters. To remove
   it, choose **Delete…** and confirm. Deleting a Smart Mailbox leaves
   the original messages and folders alone.

You can save up to 64 searches on this device. The name and filters survive
restart even when search history is off. **All accounts** includes accounts
you add later. An account-specific search disappears while its account is
paused and is deleted when the local profile is removed. If its folder is
gone, edit the search and choose another folder.

### Control search history

Open **Filters… → History**. **Remember searches for this session** starts
off. When enabled, it keeps up to ten recent searches and their filters in
memory. Choose an entry to edit or run it again. **Remove** deletes one
entry and **Clear history** deletes all entries. Turning the option off,
closing the application or losing account access clears the list.

## Read a message

Select a message in an account folder or combined mailbox. Emaild checks the
account's local copy first. When there is no copy, it asks the provider for
the selected message. Browsing the list or syncing a folder only loads
headers. Opening a message leaves its server read status unchanged.

When a message includes HTML, the **Formatted** view uses your desktop
colors and control style. It keeps headings, lists, tables, quotes and basic
emphasis. Sender colors and complex layouts may look different. Image
descriptions can appear in place of pictures.

- Choose **Plain text** to read without formatting. Choose **Show formatting**
  to switch back. This choice applies to the open message.
- Emaild uses the sender's plain-text alternative when available. For HTML-only
  messages it extracts readable text. If the renderer is unavailable or fails,
  the reader automatically shows text. A plain-text message displays markup
  literally.
- **Remote content blocked** means the reader keeps scripts, remote pictures,
  tracking pixels and other external resources disabled. The message itself
  cannot navigate to a website.
- Choose **Review links** to inspect the actual host, full destination and
  sender's label. Use the arrows to check each destination. Emaild shows up
  to 24 web links from newly fetched messages and local .eml previews.
  Older offline copies may have no list. Checking the list stays offline.
- **Open in browser** hands the displayed HTTPS address to your desktop.
  Opening it can tell the sender you read the email. HTTP, numeric or local
  hosts, internationalized names, nonstandard ports and apparent differences
  between the label and the site prompt a warning and disable opening.
  These checks cannot tell you whether a site is trustworthy.
- **Offline copy** means the message came from this device. You can reopen
  saved messages after restarting Emaild while the account stays active.
- **Headers only** means the body is unavailable or still loading. Choose
  **Read message** if offered. After a connection problem, choose **Try again**.
  If Emaild asks you to sync, refresh that folder and reopen the message.
  Older Gmail, Graph and Fastmail JMAP headers need this once to associate
  them with the provider's original message.

Emaild accepts up to 512 KiB of UTF-8 text per version of the body. If the
formatted version exceeds the limit, the reader can still show a usable
plain-text alternative. If neither version is readable, the header stays
available along with any attachments Emaild could identify. See [Send a message](#send-a-message).

Emaild keeps downloaded messages in its private local database up to the
[limit for that account](#customize-a-mailbox). Each copy includes plain text, any filtered formatting and a list
of attachments with names, types and sizes. Emaild does not encrypt this
database itself. Older copies can be fetched again after eviction. Removing a cached header also removes its body. This
can happen when refreshing an API folder drops older messages from the
current batch. Use **Load older** to find them again.

## Mark messages and manage stars

In the reader, choose **Mark as read** or **Mark as unread** to change the
message's read status. Choose **Star** to flag it for later or **Unstar** to
remove the flag. You can also change several messages without opening them.

1. Open an account folder or a combined mailbox such as **All Inboxes**.
   Search first if you want to narrow the list.
2. Choose **Select** and check the messages you want. The checkbox beside
   the selection count selects or clears the page's displayed message rows,
   including rows below the window. It excludes collapsed messages and extra
   replies shown from outside the page.
3. Choose **Read**, **Unread**, **Star** or **Unstar**. Each account handles
   its own messages. **Cancel** leaves selection mode without applying an
   action. Changing the search, page, folder or account clears the selection.

With the message list focused, use **Ctrl+click** or **Ctrl+Space** to start
selecting. Move with **Up** and **Down**, press **Space** to toggle a row,
or use **Ctrl+A** to select the displayed page rows. Press **Esc** to cancel.

### Check an update

Wait for **Updating…** to finish. Emaild changes the saved status only when
the provider confirms it. If only some changes succeed, the unconfirmed
messages stay selected. **Retry** repeats the same action for those messages
only. Emaild does not queue offline changes or retry them automatically.
After an interruption, use **Sync inbox**, **Sync folder** or **Sync all**
to check what the server saved before trying again.

- **Gmail** uses the Unread and Starred labels. Sync a smart folder after
  removing its label to refresh the list. For example, an unstarred message
  may still appear in Starred until you choose **Sync folder**.
- **Outlook.com and Microsoft 365** use the follow-up flag for stars.
- **Fastmail JMAP** requires permission for the change in every mailbox
  containing the message. You may be able to mark it read without being
  able to star it.
- **IMAP and Proton Mail Bridge** require the folder to allow saving the
  requested flag. A separate copy in another folder keeps its own status.
  Keep Bridge running when using a Proton account.

If Emaild cannot access an account, unlock your keyring and check its
[Email connection](online-accounts.md#connect-email) in **Settings → Online
Accounts**. If access has expired, choose **Reauthorize Email** or **Relink
Bridge** as appropriate. For a read-only shared folder, ask the folder owner
for write access.

## Organize messages

Open a message and choose the folder icon (**Organize…**), or use **Select**
to [check up to 100 messages on the current page](#mark-messages-and-manage-stars)
and choose **Organize…** above the list. **Ctrl+Shift+M** opens the same
choices. Use **Up** and **Down** to choose an action, **Enter** to apply it
or **Esc** to cancel.

- **Archive** files the selected messages in each account's Archive.
- **Move to folder…** opens a list of destinations in the same account.
  Search by name and select a folder to move the messages immediately.
  **Enter** in the search field chooses the first match.
- **Move to Trash** sends messages to each account's Trash or Deleted Items.
  Emaild offers no permanent deletion command. Your provider's automatic
  cleanup rules still apply.
- **Restore to Inbox** returns messages from Trash to their account's Inbox.
  To recover a different original folder immediately after a move, use
  **Undo** instead.

In combined mailboxes, Emaild offers actions the selected messages have in
common. You can archive or trash mail across accounts in one selection.
For a specific destination, select messages from just one account. If the
expected folder is missing, sync that account to refresh its folder list.

### Manage junk mail

Open a message in Inbox, Archive or a delivery folder and choose
**Organize… → Mark as junk…**. To handle several messages at once, choose
**Select** and check up to 100 on the same page, even across accounts.
Review how each account handles the selection before choosing **Move to Junk**.

- **Gmail** applies the Spam label and removes Inbox. Restoring reverses
  those changes and preserves your other labels.
- **Outlook.com and Microsoft 365** receive a junk or not-junk report
  with a request to move the message.
- **Fastmail JMAP** changes the junk keywords and folder together.
- **IMAP**, including iCloud, Fastmail with an app password and Proton Mail
  Bridge, moves mail between folders. Emaild sends no separate report.
  A server may retain a junk flag after a move back to Inbox. The message
  stays visible in All Inboxes and won't trigger an alert.

Each provider decides how to train its filter.

To recover legitimate mail, open **All Junk** and choose **Sync all**.
Select the messages and choose **Organize… → Not junk — restore to Inbox…**.
Confirm **Restore to Inbox** to return each message to its own account's
Inbox. This also works from the account's Junk or Spam folder. Both
directions require confirmation. A report has no **Undo** button.

Emaild excludes known junk from new mail alerts and removes it from
active alerts when the change reaches Emaild. Restoring a message locally
doesn't announce it as new mail.

If an action is unavailable, sync the account and check that it has a
single matching destination folder and allows changes. If a batch stops
partway through, review the remaining selection. **Retry** asks for
confirmation again. If the provider's reply was lost, sync both folders
before deciding whether to report any messages again.

### Undo a move or recover after an interruption

After you archive, move, trash or restore mail from Trash, the banner
offers **Undo** for the last confirmed action in this session. You can
switch folders before using it. Each message goes back to its original
folder when the provider confirms the reversal. If another app has moved
the message again or the account connection has changed,
sync both folders to check its current location. If only some reversals
succeed, **Undo** can retry the remaining messages when the server confirms
that they did not move. Closing the app clears Undo.

If only part of a batch succeeds, check the messages still selected.
**Retry**, when offered, applies to the remaining messages. If Emaild lost
the connection before it could verify a move, check both the original and
destination folders with **Sync folder** or **Sync inbox** before trying
again. Use **Sync all** for a combined mailbox. Emaild never repeats a move
automatically after an interruption.

### How folders differ by account

- **Gmail** archives an Inbox message by removing the Inbox label. Other
  labels remain. Emaild's **Archive** is a view of messages outside Inbox,
  Sent, Drafts, Spam and Trash. A message can appear there and under a label
  you created. Sync the view to refresh its contents.
- **Outlook.com and Microsoft 365** use the account's folders, including
  Deleted Items. **Fastmail JMAP** checks permission to remove and add mail
  in the affected folders.
- **IMAP and Proton Mail Bridge** require a writable mailbox and server
  support for both `MOVE` and `UIDPLUS`. Emaild leaves moves unavailable on
  unsupported servers. For a permissions error, check access to both
  folders with the mailbox owner. Reconnecting an account cannot grant
  permission to change a read-only folder.

## Download received attachments

Find **Attachments** below the message body. In a long message, choose
**Attachments** near the recipients to jump to the list. If an older offline
copy has no file list, choose **Check for attachments** while connected.
A failed check leaves the saved message available.

1. Choose **Download** beside a file. **Cancel** stops an active transfer.
   **Retry** starts that file again. Files that finished earlier stay available.
2. Choose **Preview** to inspect a supported image, a static PDF page,
   a [calendar invitation](#review-a-calendar-invitation) or plain text. Downloading a file never launches it. Check the sender and
   filename before opening a saved file in another application.
3. Use **Save as…** to keep a file. **Save all…** asks before downloading
   missing files one at a time, then lets you choose a local folder. If the
   full batch is unavailable, use **Save downloaded…** for the copies you
   have. See [filename conflicts](#save-attachments-to-a-folder) for replacement
   and numbering options.

If a file looks like an executable, script or desktop launcher, Emaild asks
you to review it before choosing a destination. It also warns about some
mismatches between a filename and the file header, such as a PDF disguised
as a picture. **Save all…** lists the affected files together. Choose
**Cancel** to stop the entire save or **Choose destination…** to continue.
The check examines a small part of the file locally. A file without a warning
can still be unsafe.

Emaild shows up to **10 files** per message. A file can be up to **10 MiB**
after decoding. Downloaded copies for the open message can total **25 MiB**.
An encoded size can include mail formatting overhead. Use **×** to release
a temporary copy and make room for another download. Leaving the message
releases temporary copies. Saved files and the original message stay in place.

Opening a message requests no separate attachment download. Gmail can include
small files in the message response. These stay encoded until selected and
are excluded from the offline copy. Outlook cloud references and embedded
Outlook items are unsupported. Fastmail files require a download method
available on the authorized API host. If a file is unavailable or too large,
use the provider's own mail application.

### Add a confirmation to Calendar

Open a received message to look for an **Event detected** card above the
body. Choose **Add to Calendar**, check the dates, location and time zone,
then save in Calendard. **Dismiss** hides a suggestion for this session.
A physical address uses your desktop [Maps preference](settings.md#maps).
An invitation file takes priority over a suggestion from the text.

Emaild checks the readable text locally. It recognizes common English
booking, appointment, meeting, ticket, delivery and travel confirmations
with clear dates and times. For example, a dinner confirmation might say
“Date: January 15, 2027” and “Time: 7:00 PM” on separate lines. With no
specified zone, check the suggested local time, especially when travelling.
A missing end time can produce a suggested one-hour duration. Ambiguous
dates, unsupported zones, quoted replies and multiple schedules may yield
no suggestion. Junk, Trash, Sent and drafts are excluded.

### Choose which emails become calendar events

Open **Emaild → Preferences → Calendar** and select **Save** after making
changes. The first three switches are on by default.

- **Detect events in emails** checks confirmations when you open mail.
  Turning it off leaves manual invitation previews and replies available.
- **Show event suggestions** displays cards above the message. You can hide
  these and still see the outcome of an automatic addition.
- **Detect reservation changes and cancellations** offers a review when
  a message or an invitation file identifies an existing booking. Keep
  suggestions on to see these notices in ordinary email text.
- **Default destination calendar** starts at **On this computer**. Choose
  an active shared calendar to preselect it in Calendard. Saving to it can
  share event details with its provider. If the selected calendar is
  unavailable or read-only, choose another destination in the editor.
- **Automatically add confirmed events** is off by default. Enable it only
  if you want opening a qualifying email to create a local event. This
  setting requires **On this computer** and turns off if you change to a
  connected destination or disable detection.

Automatic additions require Calendard as the enabled default and an existing,
selected local calendar. Emaild checks for a clear English confirmation,
a booking reference and a complete future schedule. Timed events require
an explicit time zone and an end time within 24 hours. Explicit all-day
events can span up to 31 days. Automatic additions check the local calendar
for conflicts. Connected calendars are excluded from that check. For
uncertain dates or overlaps, review the event manually.

Opening a message never sends a reply, imports an invitation attachment
automatically, reschedules an event or removes one. Automatic additions
do not scan unopened messages. The sender and booking reference are
claims in the message. Check unexpected bookings before relying on them.

### Review a reschedule or cancellation

A clear change with the same sender and booking reference, or an invitation
update from the same organizer with the same event ID, can offer **Review
Changes** or **Review Cancellation**. Check the sender before acting. These
identifiers help match the event and do not prove who sent the message.

Calendard checks for a saved personal copy. Compare the proposed schedule
and location with the saved details, check for overlaps, then choose **Save**.
For a cancellation choose **Keep event** or **Remove event…** and confirm.
Older changes are checked against the last recorded sequence or message date.
Edits made in another app may take time to appear.

After you save a personal copy, **View Event** checks for it again. In
Calendard, **View Original Email** returns to the source message when the
same account still has access to it in the original folder. The local link
index keeps up to 4,096 references using opaque account, folder, message and
event identifiers and dates. It does not copy message text into the event.

### Review a calendar invitation

An invitation with a physical location offers **Copy**, **View map** and
**Directions**. Check the actual destination and remove any private details
before opening [Maps](settings.md#maps). Meeting links are not map destinations.

Select **Download** and **Preview** next to an invitation. An unnamed calendar
part can appear as **invitation.ics**. Where the provider supplies the file,
Emaild can show a single event's start, organizer and location. Updates,
cancellations and recurring events have labels. Treat the organizer as a
claim in the file and check the sender before acting on it.

For a new, single, non-repeating invitation in a received message, choose
**Add to Calendar**. Check the time zone and end time, choose a calendar
and select **Save** in Calendard. If no end was supplied for a timed event,
the editor suggests one hour. This creates a personal copy without sending
a response. Opening the same invitation again checks available calendar
caches for the invitation or its saved copy. If found, Calendard shows
the existing event. Unavailable calendars and changes still in transit
cannot be checked.

With another default calendar, **Open in Default Calendar** hands it a
temporary personal .ics file with the title, location and dates. This omits
the participants, attachments and alarms. The other app controls import
and duplicate handling. Save the original separately if needed.

**View day in Calendard** opens that day using the local time zone. Only
the date goes to Calendard. The preview leaves your calendar untouched and
sends no reply. An all-day event or a floating time keeps its original
date. An ambiguous time or an unknown time zone disables the date button.

For a meeting request, **Accept…**, **Tentative…** and **Decline…** appear
when the organizer matches the message sender and an invited address matches
a verified sending identity on the receiving account. This comparison
cannot prove who sent the message. Check the organizer and select your
invited address, then choose **Create draft**. Review and send the draft
through the usual Outbox. Sending a response and saving a personal calendar
copy are separate actions.

Keep the generated `hyprshelld-rsvp.ics` file and the organizer as the
only recipient. The file becomes the calendar response when sent. Removing
it leaves an ordinary email. The exact filename is reserved for replies.
Recurring meetings and invitations that require delegation are unsupported.

The card supports single-event iCalendar files up to 128 KiB. Multi-event
calendars and unsupported formats may show only text. If the event cannot be opened, choose **Save as…** and review
the saved file in your preferred app. Meeting requests that the provider
does not expose as files may have no attachment to preview.

## Choose a From address

1. Choose **Sync inbox** to check available senders. Gmail lists the primary
   address and accepted send-as aliases. Fastmail JMAP lists individual
   addresses authorized by its mail service. Microsoft uses the primary
   mailbox address verified by Graph. IMAP/SMTP and Proton Mail Bridge use
   the [authenticated outgoing email address](#send-with-smtp).
2. Open **Preferences → Default From address**. For Microsoft or SMTP,
   you can view the verified address. For Gmail or Fastmail JMAP, choose
   a default and select **Save** to apply it on this device.
   Your provider's settings stay the same.
3. Choose **Automatic** to follow Gmail's default, falling back to its
   primary address. Fastmail JMAP uses the address matching your login when
   available, otherwise the first address alphabetically. You can override
   the choice in the editor without changing your default.

New drafts and forwards use the account default. A reply first looks for
one matching address in **To**, then checks **Cc** if To has no match.
When several addresses match at the same level, Emaild uses your default.
For example, if mail goes to your shop alias and copies your personal
address, the reply starts from your shop alias. In Sent, Emaild checks the
original sender. The address must belong to the selected account.

Sync again after adding or removing an alias. Opening mail and loading
older pages use the saved sender list. Emaild checks up to 100 entries
per account and ignores wildcard addresses. A failed address lookup can
leave the sender list unavailable even while messages sync successfully.

## Set a signature for each address

Open **Preferences → Signatures**, select an account and choose a verified
**From** address. Each alias can have its own plain-text signature on this
device. If an address is missing, [sync the account](#choose-a-from-address).

1. Enter up to 4,096 characters. Check the preview below the editor.
2. Choose **New messages** and **Replies & forwards** independently.
   A new signature starts with only **New messages** selected. Turn both
   off to keep the signature available for manual insertion.
3. For replies and forwards, choose **Before quoted text** or **After
   quoted text**. Select **Save**. To delete a saved signature, choose
   **Clear** and then **Save**.

Use **Insert signature** or **Remove signature** beside **From** for one
message. Switching addresses updates an automatically inserted signature.
If you edit its text or remove it, Emaild leaves your changes alone when
you switch addresses.

The signature becomes part of the message. Reopening or duplicating a draft
keeps its saved text, even after you change your preferences. Check the
signature before sharing an exported draft because it can include your
contact details.

## Reply or forward a message

Open a message in an account or combined mailbox. Choose an action above
the subject or use its shortcut.

| Action | Shortcut | Initial recipients |
| --- | --- | --- |
| **Reply** | **Ctrl+R** | The Reply-To address when present, otherwise the sender. For sent mail, the first available original recipient. |
| **Reply All** | **Ctrl+Shift+R** | The reply recipients and the original visible To and Cc recipients. |
| **Forward** | **Ctrl+Shift+F** | You enter the new recipients. |

1. Check the account and **From** address. Emaild selects the account
   that received the message, even in All Inboxes. You can choose another
   enabled account and one of its [available addresses](#choose-a-from-address).
   That account owns the draft and its saved files.
2. For a forward, check any files to include. All start unchecked. Emaild
   reuses downloaded files and fetches only missing selections. **Stop
   download** cancels preparation. If a download fails, try again or clear
   that file. Emaild waits for all selected files before creating the draft.
3. Choose **Create draft**. Write above the plain-text quote and review the
   recipients. Emaild removes duplicates and skips recognized addresses of
   all active accounts, including their verified aliases. Review the list
   for addresses your provider did not identify.
   If no usable reply address is available, fill in **To** yourself.
   **Bcc** starts empty. A forward can still quote the original visible
   To and Cc addresses, so review the quoted text before sharing it.

The editor opens after the first local save. If Emaild closes unexpectedly,
reopen the draft under the chosen account's **Local drafts**. Forwarded
files are independent copies. Replies preserve available conversation IDs.
Creating, editing and exporting these drafts never sends mail.

After an upgrade, an older cached message may lack separate recipient
fields. Sync its folder and reopen the message. Use **Load older** if
needed to refresh an earlier page. For Microsoft accounts, refresh the
folder once before loading older pages.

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
   and [review the message in the Outbox](#review-and-queue-a-message).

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

### Format message text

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

### Reuse a message with templates

Choose an account and open **Local drafts → Templates**. Each account
has its own library on this device.

1. Choose **New template**. Give it a unique name and add a subject,
   a message or both. Choose **Save template** or press **Ctrl+S**.
2. Select a template by name to preview the subject and plain text.
   Choose **Edit** to rename it or change its contents.
3. Choose **Use template** to start a fresh draft. **To**, **Cc** and
   **Bcc** start empty and there are no attached files. The current
   [From address and signature settings](#set-a-signature-for-each-address)
   apply just as they do in a new message.
4. Fill in the recipients and review the draft as usual. Editing the draft
   leaves the template unchanged.

To reuse text from an open draft, choose **More → Save as template**.
Emaild waits for the latest draft edits to save. It leaves out recipient
fields, attachments, the managed signature and any reply history it can
still identify from the draft's quote marker. Check the preview for pasted
addresses, quoted text and personal details before saving. Changes in this
editor apply only to the new template.

**Delete…** asks for confirmation and leaves existing drafts alone.
If another window changed the template, choose **Save as new** with a
different name to keep your edits, or cancel the edit to reload the library.

Each account can hold 64 templates. Names can use up to 80 characters,
subjects 998 and messages 32,768. Some characters, including many emoji,
count as two.

### Use recent recipients

Type part of a name or email address in **To**, **Cc** or **Bcc**. The list
shows up to five matches for the draft’s account. Matches at the start of a
name or address come first, with the most recent in each group shown first.
Addresses already in any of the three fields are filtered out, including
those in hidden copy fields.

- Click a suggestion or use **↑** and **↓** to highlight one, then press
  **Enter** or **Tab** to insert it.
- Press **Escape** to dismiss the list and keep typing. Moving focus away
  never accepts a highlighted suggestion.

Emaild remembers up to 200 addresses per account on this device. History
starts empty and grows when Emaild confirms the sent copy of a message.
It learns only from **To** and **Cc**. Choosing a suggestion in **Bcc**
does not add it to history or make it more recent. Emaild leaves received
mail, old Sent folders, unsent drafts and online contacts out of this list.

Open **Preferences → General → Recipient suggestions** and choose the
account. Changes take effect immediately.

- Filter by name or address and choose **Remove** to forget one entry.
  You can also move down from the filter and press **Delete** on an entry.
- Choose **Clear history** and confirm to remove all saved suggestions for
  that account. Your messages stay in place. A later send can add an address
  again.
- **Remember and suggest recipients** starts on. Turning it off stops
  collection and hides existing entries. Clear the history to delete them
  as well. Turning it back on resumes collection for future messages.

### Check spelling

Open a draft and choose **Spelling** beside the subject. Choose an installed
dictionary or **Off**. Emaild starts with a dictionary matching your system
language when available. Your choice applies immediately to drafts across
accounts on this device and is remembered when you reopen Emaild.

- Press **F7** to review the next underlined word in the subject or message.
  You can also right-click the word or place the cursor in it and press
  **Shift+F10**. Choose a suggestion with the arrow keys and **Enter**.
  Press **Escape** to dismiss the menu. **Ctrl+Z** undoes a correction.
- **Ignore in this draft** skips the same spelling until you change language
  or close the draft. **Add to personal dictionary** saves the word in your
  local Enchant dictionary for that language. Other applications using that
  dictionary can recognize it too.
- If you have no dictionaries, install a local Enchant provider and a language
  pack. For example, on Arch Linux install `hunspell` and `hunspell-en_us`
  for US English, then close and reopen Emaild.

Spelling checks run locally. They skip recipient fields, email addresses,
web links and quoted lines beginning with `>`. The **Spelling** dialog tells
you when checking stops early. Each field has a limit of 65,536 UTF-16 units
and 128 flagged words. You can always save or send without making corrections.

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

### Missing attachment reminders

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

### What Emaild prepares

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

## Send a message

Use [Google sign-in](online-accounts.md#add-a-google-account) for Gmail,
[Microsoft sign-in](online-accounts.md#add-a-microsoft-account) for Outlook.com
or Microsoft 365, or [Fastmail sign-in](online-accounts.md#fastmail-browser-account-sign-in)
for JMAP. These browser sign-ins need a client registration for the provider.
For mail accounts using a password, [connect IMAP and SMTP](online-accounts.md#connect-email)
or [Proton Mail Bridge](online-accounts.md#connect-proton-mail-bridge).
Enable the account in Emaild and choose **Sync inbox** to load your From
addresses.

1. [Review and queue the message](#review-and-queue-a-message). In that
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

### Send later

Emaild schedules delivery on **this computer**. The window can be closed.
Stay signed in to HyprShelld and keep the computer awake and online at the
chosen time. The account needs **Allow Emaild to run in the background** in
**Settings → Online Accounts**. You can leave Inbox checks on **Manual**.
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

Emaild restores future schedules after restart. If it misses a delivery
time, it holds the message for review. A change to account access or the
verified sender can also stop delivery. Check **Outbox** for **Needs review**.
Reschedule or cancel the schedule and review the draft. If a submission
was interrupted, use **Check status** when available before sending another
copy. Emaild never automatically repeats an uncertain submission.

### Undo Send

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

### Send with Gmail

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

### Send with Microsoft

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

### Send with Fastmail

For an app-password connection, follow [Send with SMTP](#send-with-smtp).
With Fastmail JMAP, Emaild prepares the message and attachments in the
account's Drafts folder. It supplies blind recipients separately to Fastmail.
The message in Sent omits Bcc. If a send fails after upload, a copy can remain
in Fastmail's Drafts folder. Check the Outbox before sending from another app.

### Send with SMTP

**Sync inbox** checks the outgoing login in Online Accounts. It must be a
full email address. Emaild offers only this address, even if you receive
mail at several aliases. If it is missing, check the outgoing login and
app password, then sync again. For **Proton Mail Bridge**, keep Bridge running.

Emaild authenticates again before sending. The server must support implicit
TLS or mandatory STARTTLS and password authentication using PLAIN or LOGIN.
Emaild sends blind recipients separately from the message. The copy it
saves in Sent omits Bcc.

Your IMAP server must identify one selectable Sent folder using the `\Sent`
attribute. Emaild checks it for the matching message ID and sender. After
the SMTP server confirms acceptance, Emaild saves one copy marked as read
if the server has not filed one. With Bridge, Proton files the copy.

If the Outbox still shows **Accepted** or **Status unknown**, choose
**Check status**. This never resends the message. After a lost SMTP reply
or an interrupted Sent upload, Emaild only looks for an existing copy.
If it cannot identify the Sent folder or find the copy, the entry stays in
the Outbox. Check your account before composing another copy.

### After sending

Once Emaild syncs the exact accepted copy into **Sent** and **All Sent**,
it clears the local Outbox entry. Acceptance means the provider took
responsibility for sending. A recipient's server may still reject the message
later. Check your Inbox for delivery notices.

Queued mail stays local until you confirm a send or an approved schedule
comes due. If Emaild closes during submission,
reopen the Outbox to check the result before trying to send another copy.

## Check the Outbox or cancel a queued message

Select the account and open **Outbox** below **Local drafts**. The list
shows up to 50 messages per page and keeps blind recipients and message text
private. Choose **Return to drafts** to cancel a local entry and edit it again.
This restores the saved message, including its From address, Bcc recipients,
reply information and attached files.

| Status | What to do |
| --- | --- |
| **Scheduled** | Check the delivery time and zone. Choose **Reschedule…** to change it or **Cancel schedule…** to return to drafts. |
| **Needs review** | Delivery is paused. Review and reschedule, or cancel the schedule to check the sender and edit the draft. |
| **Pending** | Use **Review & send…** when the message is ready. **Recheck**, where shown, validates a local entry without sending it. |
| **Retry available** | If needed, sync the Inbox to refresh From addresses. **Retry** checks the entry again. Sending still requires a new confirmation. |
| **Needs attention** | Follow the message beside the entry. If the sender has been removed, return to drafts and choose a new From address. If account access changed, review the draft again before queueing. |
| **Accepted** | The provider accepted the message. Choose **Check status** to sync its Sent copy without sending again. |
| **Delivery issue** | Fastmail reported a cancellation or a delivery failure. Some recipients may have received the message. Check Fastmail before composing another copy. |
| **Status unknown** | Choose **Check status** when available. Emaild checks for a submission and can finish filing a confirmed message in Sent. An interruption before submission allows a fresh review. If the outcome stays uncertain, retry and cancellation remain blocked to avoid duplicates. |

If the window loses confirmation of a move, choose **View Outbox**. The
editor protects the last saved version from further changes. If the message
is absent, check **Local drafts** under the same account. After an unexpected
exit, check both folders before creating another message.

## Find and organize drafts

Press **Ctrl+F** in **Local drafts** and type part of a subject, recipient
or attachment filename. Search checks the entire selected account, including
**To**, **Cc** and **Bcc**. The list keeps Cc and Bcc private. Search ignores
case and treats characters such as `%` and `_` literally. Message bodies and
file contents are excluded. Press **Escape** in the search field to clear it.

Combine **Recovered** and **Attachments** to find interrupted drafts with
files. Click a filter again to clear it. **Last modified** shows the most
recent edits first. Choose **Date created** to see the newest drafts first
and display their creation times. For older drafts, Emaild uses the earliest
saved revision still available, falling back to the last edit time.

Use **Next** and **Previous** to move through pages of up to 50 drafts.
Choose **Select** and check individual drafts, or choose **Select page**.
You can still open a draft by clicking its subject. Returning from the editor
keeps your search, filters, order and page. Checks stay with drafts still
on that page, including your own saved edit. Changing pages, search terms,
filters, sort order or accounts clears the selection.

With the list focused, use the arrow keys to move, **Enter** to open,
**Ctrl+A** to select the page and **Space** to toggle a check in selection
mode. **Escape** leaves selection mode. Choose **Discard** or press
**Delete** to review the count and account. **Cancel** has focus first.
Confirming permanently removes the selected drafts, their saved revisions
and the attached copies. Original files are unaffected. If a selected draft
changed elsewhere or disappeared, Emaild cancels the whole operation. Choose
**Retry** to reload the list and review your selection.

## Duplicate a draft

In a nonempty draft, choose **More → Duplicate draft** or press **Ctrl+D**.
Emaild finishes saving your latest edits, then opens **Draft copy** in the
same account. Both drafts keep the same subject, message, To, Cc, Bcc and
attached files. You can edit or discard either one independently. Duplicating
an untouched recovered draft leaves the original marked **Recovered**.

If Emaild cannot confirm creation, the original stays open. Check **Local
drafts** before trying again in case the copy was saved.

## Export a draft as an email file

1. Choose **More → Export .eml…** or press **Ctrl+Shift+E**. Complete or
   remove any unfinished **To** or **Cc** addresses first. You can leave
   both fields empty.
2. Review the subject, visible recipients and attachment count. **Bcc stays
   private** in the local draft. The file includes the plain-text message,
   any formatted version and all attached copies. Replies can also include conversation IDs.
   Check these details before sharing the file.
3. Select **Choose location…** and pick a local folder and filename. Emaild
   suggests a name based on the subject and adds `.eml` if needed.
4. If the name is taken, **Keep both** creates a numbered copy, such as
   `Field notes (2).eml`. **Replace** overwrites the existing regular file
   after confirmation. **Cancel** leaves it untouched.

Open the file in an email application that supports `.eml`. It is marked
as an unsent draft. Depending on the application, it may open in a message
viewer or an editor. Emaild leaves the sender unset. Exporting never sends
mail or changes the local draft.

## Open an email file

Choose **Open .eml…** (**Open…** in a narrow window), press **Ctrl+O** or
drop one local `.eml` file onto the main Emaild window. In the draft editor,
dropping a file attaches it to the draft. Finish editing first if you want
to preview another message.

You can also choose **Open With → Emaild** in a file manager or give Emaild
one filename in a terminal.

```sh
hyprshelld-email "Field notes.eml"
```

You can preview a file without an active mail account. The preview uses the
same [formatted and plain-text views](#read-a-message) as the inbox. Select
an attachment to preview it or save a copy. **Close** or **Escape** leaves
your drafts alone.

### Make an editable copy

1. Check the subject, visible recipients and attachments. The sender shown in
   the file is for reference only. Emaild ignores any **Bcc** header.
2. Under **Save to**, choose an active Emaild account. If none is available,
   close the preview and [enable an account](#give-an-account-access).
3. Choose **Import as draft**. Emaild saves a new local copy and opens it for
   editing. A shortened preview still imports the full plain text. For HTML-only
   mail, the draft uses the extracted text. Formatting stays in the preview.
   The original file stays unchanged. Nothing is sent.

The file must be a regular local file up to **40 MiB** with a readable plain
or HTML body. The [draft attachment limits](#attach-files-to-a-draft) also apply.
Encrypted messages, incomplete files and attachments with
unsafe names cannot be imported. If a save cannot be confirmed, check
**Local drafts** before trying again.

## Add and review recipients

Type an address in **To**, **Cc** or **Bcc**. Press **Enter**, type a comma
or semicolon, or move to another field to turn a complete address into a
recipient chip. You can paste a list separated by commas, semicolons, tabs
or line breaks. Put names containing commas in quotes, as in
`"Ellis, Mara" <mara@example.test>`.

Choose **Review** to visit a possible mistake or duplicate. Emaild checks
common address formats locally. It compares the full address across all
three fields, ignoring capitalization and display names. It keeps both
entries so you can decide which one belongs in the draft. An address
with a different +tag counts separately. Review can reveal a hidden
**Cc** or **Bcc** field.

Select a chip to edit the full name and address. Press **Enter** to apply
the edit or **Escape** to undo it. Use **×** on a chip to remove it.
When the row fills up, use the arrows to reach the other recipients.

| With keyboard focus | Keys | Action |
| --- | --- | --- |
| Start of the text entry | **Left** or **Backspace** | Focus the last chip |
| Chip | **Left** / **Right** | Move between recipients |
| Chip | **Home** / **End** | Go to the first chip or the text entry |
| Chip | **Enter** or **F2** | Edit the recipient |
| Chip | **Delete** or **Backspace** | Remove the recipient |

Unfinished addresses and warnings do not prevent autosave. Reopening a
draft restores the last saved text, including an edit in progress. Each
field holds up to 4,096 characters. If an edit exceeds the limit or includes
unsupported control characters, Emaild keeps the previous entry and shows
a warning. Split a long list or shorten it before trying again.

## Attach files to a draft

Select **Attach files** or drop files onto the editor. You can attach up to
**10 files** per draft, **10 MiB per file** and **25 MiB in total**. The editor
shows the combined size. If one file is too large, unavailable or invalid,
Emaild skips the entire selection and keeps the files already attached.
Choose regular local files. Folders, symbolic links and web addresses
are unsupported.

Select a filename to preview its saved content. Use the arrows to reach
files that don't fit across the editor. Emaild can preview PNG, JPEG and
WebP images when a suitable image reader is available, and up to 16 KiB of
UTF-8 text. It displays text literally.

For a single-event calendar file, see [invitation previews](#review-a-calendar-invitation).
For PDFs, use the page arrows to view one page at a time. Previews are
static images. Password-protected documents, PDFs over 1,000 pages and
unusually large pages may have no preview. You can still save the whole
file, including when the preview is unavailable.

Emaild saves a copy with the draft. Wait for the autosave to finish or use
**Save and close** before moving or deleting an original. Later changes to
the original won't change the copy. Select **×** beside a file to remove
it from the draft. Removing a copy or discarding the draft leaves the
original untouched.

## Save attachments to a folder

To save one attachment, select its name, choose **Save as…** and pick a
filename and location. To save every attachment, choose **Save all…** in
the editor and pick a local folder. Either action leaves the draft intact.

If several attachments have the same name, Emaild numbers the copies, for
example `notes (2).txt`. If names already exist in the destination folder,
review the list before saving.

- **Keep both** preserves existing files and numbers the new copies.
- **Replace** or **Replace all** overwrites the listed files. This choice
  is unavailable if any listed item is a folder, link or special file.
- **Cancel** stops the entire selection before any files are written.

If a file changes while you decide, Emaild may ask you to choose the
destination again. If saving stops partway through a batch, check the
reported count and the destination folder. Completed files remain there.

After a successful save from a draft or a received message, use **Show in
Folder** to locate the saved copies. Email checks that the files are still
there and unchanged. A running file manager that handles desktop reveal
requests can select the actual filenames, including numbered copies.
Otherwise Email opens their folder with the default folder application.
This action never opens the attachment itself.

To attach a local file from [Files](files.md), drag it into the open
draft and review the attachment list before sending.

### Attachment keyboard controls

| Where | Keys | Action |
| --- | --- | --- |
| Editor | **Tab** / **Shift+Tab** | Move between controls |
| Editor | **Ctrl+Shift+S** | Save all attachments |
| Attachment | **Left** / **Right**, **Home** / **End** | Move between files, or jump to the first or last |
| Attachment | **Enter** / **Delete** | Preview the file or remove it from the draft |
| Preview | **Ctrl+S** | Save a copy of the file |
| PDF preview | **Page Up** / **Page Down**, **Left** / **Right** | Change pages |
| PDF preview | **Home** / **End** | Jump to the first or last page |
| Preview or confirmation | **Escape** | Close the preview or cancel the pending choice |

## Recover your work

After an unexpected exit, reopen the same account and look for **Recovered**.
Open the draft to review the sender, message and attachments from the last
completed autosave. Changes after that save, including files still being copied, may
be missing. **Save and close** clears the recovery marker.

Changing your default does not change an existing draft. When its saved
address becomes unavailable, the editor keeps that address visible with
a warning. You can keep editing, sync again or explicitly choose another
address. Choose an available address before duplicating such a draft.
Drafts saved before address selection became available keep their original
account without an assigned alias.

If saving fails, keep the editor open. Correct any reported field or storage
problem and try again. If a newer revision exists, **Save a copy** preserves
your text and attachments separately. If Emaild loses access to the account, the editor
becomes read-only. Copy your unsaved text before leaving if access cannot be
restored. **Leave editor** asks before dropping unsaved changes and keeps
any copy already saved. A draft never moves to a different account on its own.

## Change the window layout

Emaild follows the [desktop control style](appearance.md#choose-a-control-style)
for account selections, panels, dialogs and buttons. Change it in
**Settings → Appearance**. The choice applies while Emaild is open.

Choose **Preferences** to change [conversation grouping](#read-conversations),
list spacing and the reading layout.

- **Message list density** — Compact reduces spacing in Local drafts. For
  messages, Comfortable includes previews and Compact hides them.
- **Reading pane** — show messages beside the list or open them separately.
  A narrow window always uses one page at a time.

Choose **Save** to keep your choices. If saving fails, the dialog stays open
with your edits. If the configuration service disconnects, wait for it to
reconnect and review your choices before saving. Closing the dialog with
unsaved changes asks before discarding them.

Emaild keeps remote images disabled in messages and local previews. Mail
content stays out of Searchd.

## Pause or remove one account

Use the account's Email card in **Settings → Online Accounts**:

- **Pause Emaild** blocks new credential leases, asks the engine to checkpoint
  the exact active generation, and retains the profile plus any local drafts,
  templates, queued work and other retained state.
- **Retry pause** appears when that safety acknowledgement could not be
  confirmed. Access remains fail-closed while you retry.
- **Remove from Emaild** safely pauses first, then removes the Emaild binding.
  An empty profile or one containing only cached folders, headers and message text
  is removed. A profile containing protected local work
  is retained without account access so templates, drafts and queued work are not
  silently destroyed. The underlying Online Account Email authorization
  remains connected.
- **Disconnect** removes the Online Account Email authorization and its
  dedicated credentials. Remove the account from Emaild first.

Pausing or removing access never deletes provider messages. A successful pause
also does not claim that previously submitted remote work was reversed.

## Turn Emaild off

Disable **Emaild** under **Settings → Components → Shell Applications**. The
engine first checkpoints its profile stores and reports a generation-bound
safety acknowledgement. Emaild then disappears from HyprShelld search results
and launch requests are blocked.

Disabling the application retains its preferences, profiles, drafts, outbox and
other local state. Re-enabling Emaild also resumes any previously scheduled
inbox checks for accounts that still have access. Component disablement
does not disconnect an Online Account or revoke provider-side authorization.

## Storage, privacy and troubleshooting

Emaild uses a private catalog plus a separate private database for each enabled
profile. The directories are owner-only, and unsafe links, ownership or file
types are rejected instead of followed. This protects the store from accidental
sharing; it is not a claim that the local mail database is encrypted at rest.

If Emaild says it is unavailable, check that both `hyprshelld-emaild.service`
and the HyprShelld configuration service are running. Closing and reopening the
window does not repair a locked keyring or a provider connection; review that
account in Online Accounts instead. Do not delete Emaild's data directory to
clear an activation or pause error, because it may contain retained drafts or
queued work.

An account shown as **Enabled for Emaild** has a saved activation receipt.
Open Emaild to inspect the engine's current local status. **Emaild pause not
confirmed** means new credential leases are blocked but the exact engine pause
acknowledgement is still missing; choose **Retry pause** before disconnecting
Email or removing the Online Account.

## Use Contacts

Under **Preferences → Recipient suggestions**, choose the sending profile
and select **Use Contacts**. Review the permission in Contacts. Use **Revoke
access** to remove these suggestions. Recent recipients have a separate
control. Names and addresses are matched in the composer, including when you
type in Bcc. Contacts does not receive the typed text or other recipients.

Use the address picker beside a recipient field to choose one address without
granting continuing access. If Contacts is unavailable, enter an address as
usual. Changing profiles clears Contacts suggestions for the previous profile.

For a received message, choose **Contacts** to review the sender or
a visible To or Cc address. Check the actual address before creating or
updating a card. A name match does not verify a sender. On a downloaded vCard,
select **Review in Contacts** and check the cards and possible duplicates
before importing.
