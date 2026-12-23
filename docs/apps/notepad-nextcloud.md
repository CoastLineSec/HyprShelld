# Sync with Nextcloud

[User guide](../index.md) · [Notepadd](../notepadd.md)

1. [Turn on Notes](../accounts/notes.md#turn-on-nextcloud-notes) for a saved
   Nextcloud account in Online Accounts. Sync is optional and starts off.
2. Open **Notes** in Notepadd. Choose the account above **Search notes**.
   Search and the list now show that collection. Choose **On This Computer**
   to return to local notes.
3. Choose **New Note** and check the destination. A new note starts in the
   selected collection. To send a copy of a file or an existing note, choose
   **Save to Notes** and explicitly select the account. This dialog defaults
   to local storage. Scratch Pad can only be saved locally.

Notepadd checks your enabled accounts on launch, after edits and about every
three minutes while open. Choose **Sync** to check now. **Pending** means
the change is saved on this computer and waiting to sync. If you quit while
offline, reopen Notepadd when connected. Check **Up to date** before
switching devices. Signing in alone does not verify the Notes service.

**Pin** changes the Nextcloud favorite. To edit a read-only note, save a
local copy. Notes are edited as plain text, including Markdown.
Keep titles within 120 characters and text within 2 MiB. Sync supports
complete lists of up to 10,000 notes per connection and responses up to 5 MiB.

**Delete** queues removal from Nextcloud and other synced devices, even
when offline. If Notepadd finds a newer version before deleting, it keeps
that version and cancels the queued deletion. An edit arriving between the
last check and the server processing the deletion can still be lost. Finish
editing and sync on the other device before deleting a shared note.

## Recover changes or stop syncing

- If access is denied, keep the pending copy. Check **Settings → Apps & accounts → Online
  Accounts**. Replacing the sign-in starts a new connection. Use **Keep
  Locally** on the disconnected collection and compare your copy with
  Nextcloud before copying it into the new collection.
- If both versions changed, the server version stays in the account. Look
  under **On This Computer** for your copy marked **(conflict)**. If the
  server deleted a note you edited, your version also moves to local storage.
- **Unconfirmed** after an interrupted upload means Nextcloud may already
  have created the note. Notepadd avoids sending it again. Choose **Keep
  Locally**, check Nextcloud and only make another copy if needed.
- After you turn off Notes or remove the account, select its **Disconnected**
  collection. **Keep Locally** moves cached notes and edits to **On This
  Computer** and cancels pending deletions. **Remove Copies** permanently
  deletes these copies, including unsent changes. Both choices require
  confirmation and leave the server alone.
