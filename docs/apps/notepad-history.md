# Get a note back

[User guide](../index.md) · [Notepadd](../notepadd.md)

## Restore a deleted note

1. Open **Notes** and select **On This Computer**.
2. Choose **Recently Deleted** at the bottom of the sidebar. The newest
   deletions appear first. Each entry shows when it expires.
3. Choose **Restore** to return the note to the library and open it.
   The note keeps its text, pictures, captions, picture order, pin, folder
   and tags. If you removed its folder in the meantime, Notepadd recreates
   it. Existing search terms and filters still apply to the sidebar.

Deleted notes stay in local storage and disappear from normal searches.
After 30 days they expire automatically. If Notepadd is closed at that
time, it cleans up expired notes the next time it opens the library.
To remove one sooner, choose **Delete Forever…**, check the note title
and confirm **Delete Forever**. This also removes the pictures stored
with the note. Separate files and exported images stay on disk.
Permanent deletion cannot be undone.

Recently Deleted covers notes under **On This Computer**, including copies
you chose to **Keep Locally**. It excludes Scratch Pad, files, account
deletions and **Remove Copies**. Check the separate instructions for
[Nextcloud](notepad-nextcloud.md) and [Fastmail](notepad-fastmail.md).

## Compare and restore earlier versions

Open a saved note under **On This Computer**. Choose **History** in the
status bar or press **Ctrl+Alt+H**. Notepadd saves pending note edits
before opening history. If a save fails, resolve the conflict first.

1. Pick a timestamp or use **Older** and **Newer**. The most recent
   version appears first. Each version shows when Notepadd saved it
   to history.
2. Compare the earlier version (−) with the current note (+). The
   comparison shows changed lines with context, title changes, and
   picture additions, removals, moves and captions. Large changes
   may show a summary. Restoring uses the full version.
3. Choose **Restore Version…**, then **Restore**. Your current title,
   text and pictures become the newest history entry. To undo the
   restore, open **History** again and restore that entry. While you
   review a version, a change in another window can make it unavailable.
   Reopen the note and check its history again.

While you type, Notepadd keeps a version about every five minutes. It also
keeps the text from before you began editing, the text you explicitly
save, and versions before larger deletions. History still tracks a local
note's title, text or pictures. A restore keeps its current pin, folder,
tags and any retained original Fastmail message. Changing the pin or
organizing a note alone does not create another version. History stays
in the local, unencrypted note database. It excludes active account
collections, Scratch Pad, ordinary files and drafts. A note you
**Keep Locally** starts building history with its next local edit.

## Set history limits

Open **Preferences → Note History…** to see how much history uses and
adjust the limits. History is on by default.

| Limit | Default | Range |
| --- | --- | --- |
| Keep for (days) | 30 | 1–365 |
| Versions per note | 100 | 1–500 |
| All history (MiB) | 128 | 64–2,048 |

The oldest versions go first when a limit is reached. The storage limit
counts saved history data across all local notes. Versions share unchanged
pictures. The database file also contains the current notes, indexes and
space SQLite can reuse. **Defaults** resets the controls. Applying shorter
limits or switching off **Keep previous versions** asks for confirmation.
Switching it off permanently removes all versions and keeps current notes.

Expired versions disappear from history. Notepadd cleans them up when
the library opens, during version saves and hourly while open. A note
in **Recently Deleted** keeps its remaining history subject to those
limits. Permanent deletion removes it too.

To move saved notes between computers, [make a portable backup](notepad-backups.md).
