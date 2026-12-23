# Set up Secret Folder

[User guide](../index.md) · [Files](../files.md)

Secret Folder is off by default. Go to **Files settings → Privacy · Secret
Folder**, turn on **Enable Secret Folder** and choose **Set up or open
Secret Folder…**. You need local storage, UDisks2 and ext4 support.

1. Use the default password protection, or select **Require this TPM 2.0
   as well as a password** if available. This binds normal unlock to this
   machine. A TPM reset or replacement requires your recovery key.
2. Select **Next**. Write down the recovery key offline and keep it separate
   from your computer and backups. Anyone with this key can unlock the folder.
3. Enter the full key again, including dashes. Set and confirm a separate
   password of at least 12 characters. Choose **Create**, then **Unlock**.
   Test recovery with a disposable document before relying on the folder.

Open the folder again through **More actions → Unlock Secret Folder…**.
The sidebar shortcut appears while unlocked. To keep it visible while
locked, turn on **Show shortcut when locked**. Hiding it leaves the
container’s existence and size visible to other tools.

## How storage grows

Creating Secret Folder reserves 512 MiB. Files automatically adds space
when an import needs it, including in folders created with an earlier
version. There is no capacity to select. Files reuses space freed by
deletions inside the folder. Deleting a document does not shrink the
encrypted filesystem.

While unlocked, the container is a sparse file. Other tools may show a
large **apparent size**. Check **size on disk** for actual usage.
Growth requires a local filesystem that supports sparse files and space
reservation. Files reserves space before expanding ext4 and keeps a
margin of free space on the host drive. If growth fails, the original
stays in place. Check free space and storage permissions, then retry.

Automatic growth runs during **Import…**. External editors writing
directly to the open folder can only use the space already available
inside it.

## Work with private documents

- **Import…** copies a local file. The original stays in place. The folder
  accepts up to 4,096 individual files in one list. Directories, symbolic
  links and hard-linked files are excluded.
- **Open…** asks before handing supported documents to an external app.
  While unlocked, other programs running as you can access files and may
  keep their own history, temporary files or copies.
- **Export…** asks before saving an **unencrypted** copy. Choose a new
  filename. Copies and backups need a local filesystem that supports
  private temporary files.
- **Delete…** requires confirmation and permanently removes a document.
  Files keeps this location out of regular Trash, search, recent items,
  saved tabs, previews, transfers and drive sync.

Choose **Lock** when you finish. Closing the dialog alone leaves the
folder unlocked. Files requests a lock after 10 minutes of inactivity in
Files, when the last window closes, when the desktop locks and on sleep
or session shutdown. Change the timer to 1–120 minutes in Files settings.
**Lock pending** means the storage may still be accessible. Save and close
external documents. Files retries while running and makes a bounded
cleanup attempt on service exit. Confirm the lock before leaving a shared
machine.

## Back up and recover Secret Folder

While locked, save an encrypted backup under a new name. Keep the recovery
key separately. **Restore encrypted backup…** is available during setup
when no folder exists. Choose a trusted backup and enter its recovery key.
A backup retains the credentials it had when created, even after you
change the current password. On different hardware use the recovery key
to unlock a TPM-bound backup.

Select **Use recovery key** to unlock or change a
forgotten password. Changing a TPM-bound password requires the original
TPM. If you lose both ways to unlock the folder, Files cannot recover it.

Turning off Secret Folder requests a lock and preserves the container.
**Remove folder…** requires unlocking credentials and typing `DELETE`.
This permanently deletes the container. Keep a verified backup first.
