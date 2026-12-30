# Bring your inboxes together

[User guide](../index.md) · [Emaild](../emaild.md)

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

## Include an alias folder

If you route an alias to its own folder, select that folder and turn on
**Include in All Inboxes**. Then use **Sync all** in **All Inboxes**. Repeat for
each folder you want to include. Your choices are saved on this device.
Turning the option off keeps the original folder and its mail intact.

If several addresses share one Inbox, check the visible recipients on the
message. Emaild cannot reliably tell which alias received a message when
the provider omits that address, for example after blind copying or forwarding.
Emaild leaves your delivery rules alone.

## Find older mail

**Newer** and **Older** move through saved pages of up to 100 headers.
**Load older** requests another batch from the server
when there is more to fetch. Each request covers up to 50 headers per folder.
Emaild waits for the participating accounts, then continues after the last
message you saw, even if it has since disappeared. If previously unseen mail
belongs between the first and last messages you passed, Emaild reopens the
first page containing one of those messages. New arrivals above that range
are available through **Newer**. Snoozed mail stays hidden until due.
Missing IMAP identifiers can leave gaps. A manual Gmail, Graph or JMAP refresh
starts a new page sequence for that folder. Scheduled checks keep older cached
pages when refreshing the latest headers. If a burst of mail fills the whole
new page, use **Load older** to fill any gap. Server counts can include
messages you have yet to load.

An IMAP folder starts with one recent page. Later checks work forward in
batches of up to 50 headers, skipping unused message numbers. You can open
or change mail during catch-up. **Checking more mail…** means Emaild is
still working through the folders. You can load older mail or check a
different folder in the meantime. Emaild resumes the interrupted check
automatically. **More mail to fetch** means a check reached its limit
with new mail still missing. Use **Sync** again to continue from the last
saved page. **Sync needs attention** takes priority if another check failed.
You can still use the mailbox and retry the failed check.

If a refresh fails, the last saved page for the folder stays available.
Check the Email connection in Online Accounts and try the sync again.

Emaild checks the opened IMAP Inbox before discarding old messages after
a server restore. An outdated count in the folder list cannot erase them.
Custom tags with brackets or plus signs do not interrupt synchronization.
A damaged display name can show replacement characters. When replying,
check the recipients. If damaged text in an address comment could hide
another recipient, **Reply All** warns you about the incomplete list.
An unreadable **Reply-To** leaves the recipient blank.

## Protect Fastmail notes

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

For saved notes, see [Notepadd and Fastmail](notepad-fastmail.md).
