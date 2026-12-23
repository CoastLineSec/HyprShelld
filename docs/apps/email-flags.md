# Mark messages and manage stars

[User guide](../index.md) · [Emaild](../emaild.md)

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

## Check an update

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
[Email connection](../accounts/email.md) in **Settings → Apps & accounts → Online Accounts**. If access has expired, choose **Reauthorize Email** or **Relink
Bridge** as appropriate. For a read-only shared folder, ask the folder owner
for write access.

[Move or archive the selection](email-move.md)
