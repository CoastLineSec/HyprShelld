# Back up and restore local notes

[User guide](../index.md) · [Notepadd](../notepadd.md)

1. Choose **Notes → On This Computer → Backups…**.
2. Choose **Create Backup…** and select a private local folder. Use a
   direct path outside the Secret Folder and Notepadd storage. Resolve
   any unsaved local note conflicts first.
3. Wait for the saved filename. Keep the whole `.notepadd.zip` file.
   You can copy it to another computer. A second backup on the same day
   gets a number such as `Notepadd-2026-12-21 (2).notepadd.zip`.

**Backups are unencrypted.** Anyone with the file can read the notes,
original pictures and their metadata. The backup includes every saved
note under **On This Computer**, even ones hidden by filters. It keeps
picture order and captions, folders, tags, pins and modification times.
Copies you chose to **Keep Locally** can also include the original
Fastmail message. Account collections, Recently Deleted, Scratch Pad,
ordinary files, unsaved drafts and version history stay out.

To recover notes, choose **Backups… → Open Backup…** and select the file.
Notepadd checks the archive, checksums and contents before showing the
selection. Checksums help detect damage. Only open backups you trust.

- **New only** is the starting selection. A note already in the library
  or Recently Deleted, or one sharing a title with a local note, starts
  unchecked. Select it to restore an independent copy with the original
  title. Existing and deleted notes stay unchanged.
- Select individual notes or use **All**, **None** or **New only**.
  When filtering, these buttons affect only the matches. Check the
  total selected count before continuing.
- Selected notes bring their folders with them. Leave **Include empty
  folders** checked to recover those too. Folders with matching names
  are reused.
- Choose **Restore** to add the selection to **On This Computer**.
  Clear sidebar filters if a restored note is hidden. Restoring leaves
  account collections untouched.

The archive limit is 256 MiB with up to 10,000 notes, 10,000 pictures
and 10,000 folders. The index must fit within 16 MiB. A damaged or
unsupported backup cannot be partially restored. Try another backup
if validation fails. If a match changes during review, reopen the
backup and check the selection again.
