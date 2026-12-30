# Copy, move and rename files

[User guide](../index.md) · [Files](../files.md)

## Create a folder or rename an item

1. Choose **New folder**, or select a file or folder and choose **Rename**.
2. Enter a single name. When renaming a document, Files selects the part
   before the final extension so you can leave the extension in place.
3. Press **Enter**. If the name is already taken, change it and try again.
   Files leaves the existing item in place. A name beginning with a dot
   turns on hidden files so you can see the result.

If the folder or selected item changed while the dialog was open, cancel,
refresh and check the selection. If you lose access to a folder, choose
another location in Places. Refresh to retry after access returns.

## Select and organize items

Hold **Ctrl** while clicking to add or remove individual items. Use **Shift**
to select a range or **Ctrl+A** to select everything in the view.

| Action | Shortcut |
| --- | --- |
| Copy or cut selected items | **Ctrl+C** or **Ctrl+X** |
| Paste into the current folder | **Ctrl+V** |
| Duplicate in place | **Ctrl+D** |
| Copy absolute paths as text | **Ctrl+Shift+C** |
| Review transfers | **Ctrl+J** |

To move items, cut them in Files, open the destination and paste. You can
also right-click a folder and choose **Paste into folder**. A cut from
another application is treated as a copy.

Drag items onto a folder or into empty space. Check the destination before
choosing **Copy**, **Move** or **Link**. Drops from other apps offer only
**Copy** and **Link**. A symbolic link points to the original path. Moving
the original can break the link. Use **Make symbolic link** beside the
original, or copy items and use **Paste as link** at the destination.

To rename a group, select the items and press **F2**. Enter a name and
starting number. Review the preview before choosing **Rename**. For example,
two text files become `Notes 01.txt` and `Notes 02.txt`. Files keeps the last
extension of each filename.

## Review transfers and resolve conflicts

Press **Ctrl+J** to check progress. An accepted transfer can continue after
you close Files. Reopen Files to answer a question or check the result.
**Cancel** stops remaining work. Items already transferred stay in place.

When a name is taken, compare the incoming and existing items. Choose
**Keep both** for a distinct name or **Skip** to leave the existing item
alone. For eligible regular files, **Replace…** asks for confirmation.
Replacement cannot be undone. **Apply to remaining conflicts** applies
only to this transfer. **Keep both** skips names reserved for other items
in the same batch. Files never merges conflicting folders.

If a transfer was interrupted, check the original and destination before
choosing **Retry**. Use **Ctrl+H** to check any hidden
`.hyprshelld-transfer-…` folder mentioned in the message for recovery data.
On kernel-mounted SMB shares, Files checks the server’s version at
confirmation and again during replacement. If the old file changes or
cannot be verified, check the destination and any recovery folder named
in **Transfers** before trying again.

On drives without atomic replacement, the destination name briefly
disappears while Files keeps the old file as `previous` in that folder.
If a different item takes the name, Files leaves it alone and reports
where to recover the old file. If a share keeps a read-only or open
file after replacement, **Transfers** identifies the retained file or
folder. Check it after closing the old document.

If a server stops answering, it may still finish a move. Check both
locations before deleting either item or retrying. A folder at the new
location can be empty. Check any recovery folder shown, including
`.hyprshelld-archive-…` after extracting a ZIP. Wait for the connection to
recover and verify the contents first.

Files may leave the original in place if it cannot verify a move.
Files requests the original dates, but NFS and SMB servers can assign
different timestamps after a copy or move. Network shares can also
assign their own permissions. On shares without
exclusive rename support, Files uses a temporary hard link to publish
files without overwriting a different item. If both operations are
unavailable, choose another destination.

When you copy, duplicate or move a folder across filesystems, Files
preserves hard links between regular files inside that folder, including
its subfolders. Editing one linked name changes the others in the new copy.
The copy is independent of the source. Names in separately selected items
are handled independently.

If the destination cannot create the links, Files warns you in **Transfers**
and saves independent copies. For a cross-filesystem move it also keeps the
original folder. Review the copies before removing anything.

Files copies tags and other user attributes, including download addresses,
to destinations that support them. If tags or other attributes cannot be
saved, **Transfers** shows a warning and a move keeps the original.
Missing download origin or referrer addresses alone do not trigger a warning.

Files preserves POSIX access lists where supported and restricts group
and public permissions when a destination rejects an access list. Sparse
files keep holes on supported drives. On other drives, a copy can require
the full file size in free space.

Files keeps transfer records, including paths, in your private state
directory, normally `~/.local/state/hyprshelld/files/transfers`. It retains
up to 12 recent completed or cancelled records. Choose **Dismiss** to remove
a finished record without affecting your files.

## Create or extract a ZIP

Select files or folders and choose **Create ZIP…** or press **Ctrl+Shift+Z**.
If Files detects that a selected folder changed, review its contents,
select it again and retry.
Right-click a ZIP and choose **Browse and extract…** to review its contents
before extracting into a new folder. Choose an unused name for the output.

Files supports unencrypted stored and deflated ZIP entries. It rejects
unsafe paths, links, special files and duplicate destinations. Limits are
4,096 entries, 32 levels, 128 MiB of input for creation, 160 MiB per ZIP
and 512 MiB when extracted.

For a mistaken move, check [Undo and Trash](files-recovery.md).
