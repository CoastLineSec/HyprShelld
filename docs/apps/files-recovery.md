# Recover files from Trash

[User guide](../index.md) · [Files](../files.md)

Select items and press **Delete** to put them in **Trash**. If Trash is
unavailable on a volume, Files leaves the original in place.

Choose **Trash** in the sidebar. Tick the items to recover or use
**Ctrl+click** to toggle individual items, **Shift+click** for a range
or **Ctrl+A** for all. With the list focused, use **Ctrl+Up** or **Ctrl+Down** to move
without changing the selection and **Space** to toggle a row.

- **Restore** or **Enter** returns the selection to its original folders.
- **Restore to…** lets you browse for another folder or type its absolute
  path. This works even if the original folder is gone. Choose an existing
  folder on the same volume as the trashed items, using a path without
  symbolic links. To recover to another
  drive, restore on the original volume first and then move the files.
- **Keep both for duplicate names** adds numbers to conflicting names.
  Files checks the selection before restoring and never overwrites an
  existing item. If a restore stops partway through, review the destination
  and the remaining items in Trash before trying again.

**Ctrl+Z** undoes the last eligible operation in this session. It can restore
trashed items, move a renamed or moved item back, or send newly created
folders, copies and links to Trash. Undo checks the result before changing
it. Replacement, partial transfers, large batches and moves from several
original folders may have no undo record.

**Shift+Delete** asks before permanently deleting a selection. Inside Trash,
**Delete…** permanently removes the selected entry. **Empty Trash…** removes
the entries you reviewed. If another Files window changes the list while
you are confirming, cancel and review the updated list before trying again.
Permanent deletion cannot be undone.

If a move stopped partway through, [check the transfer](files-transfers.md#review-transfers-and-resolve-conflicts)
before deleting anything.

## Check ownership and permissions

Press **Alt+Enter** on an item, or with nothing selected for the current
folder. **Properties** shows the location, type, modification date, owner,
group and permissions. On items you own, choose an available group or
change read, write and execute access, then choose **Apply**. Execute access
on a folder lets people enter it. Changes apply to that item alone.

The desktop session's existing privileges determine which changes are
available. Owner changes require administrative privileges. Files does not
elevate privileges or edit permissions through symbolic links.
