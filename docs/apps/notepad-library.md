# Organize notes with folders and tags

[User guide](../index.md) · [Notepadd](../notepadd.md)

Try a **Weekends** folder and a **Hike** tag. A note fits in one folder.
Tags let you find a hike across several folders.

## Organize local notes

1. Choose **New note**. If you have online collections, select **On This
   Computer**. Enter a title and press **Enter**. Wait for **Saved locally**
   or press **Ctrl+S**.
2. Select **Organize**, choose an existing folder or **New**, then add
   tags such as `Travel, Hike`. Select **Save**.
3. Choose **Pin** to keep a note at the top. **Rename** changes its
   title. Notes can share a title. **Unfiled** takes it out of its folder.

Each note accepts 16 tags of up to 48 characters each. A leading `#` is
optional. Duplicate tags count once. Avoid commas, newlines and the name `*`.

The filter icon beside **All notes** opens **Sort and Filter**.
To rename or remove a folder or tag throughout a collection, choose
**Edit** beside it. **Remove** keeps every note. Empty folders
remain until removed. Tags disappear when unused. Organization stays on this
computer even for synced notes. **Keep Locally** carries it along.

## Find notes with pictures

1. Choose a collection. Press **Ctrl+Shift+F** and search for `#Hike` or
   `sunrise`. Search checks titles, saved text, folders, tags and saved
   captions. It ignores case and skips text inside pictures.
2. In **Sort and Filter**, combine a folder, a tag and **With pictures only**, then
   **Apply**. The filter includes pictures in downloaded Fastmail originals.
   Press **Enter** to open the first match.
3. Sort by date or title in either direction. Sorting persists. Filters
   clear on restart or when you switch collections.

**Clear** below the search field drops filters while keeping the query
and sort. **Sort and Filter → Reset → Apply** also restores newest first. A new
note inherits the filtered folder and tag. Search and picture filters clear.

## Move text into a note

| Start with | What **Save to Notes** does |
| --- | --- |
| Untitled draft | Turns this tab into a note. |
| Named file | Opens an independent copy including unsaved edits. Leaves the original tab and file alone. |
| Scratch Pad | Moves the text into a local note and clears the pad everywhere after saving. |

**Save As…** writes a file and switches to it. On Scratch Pad, close a
document tab first if all 24 are in use. Canceling keeps the pad. When
two views disagree, copy your edits elsewhere before choosing **Reload**.

## Keep a copy

If saving fails, keep the tab open. Check space and permissions, then
**Retry**. If the original changed or disappeared, save your copy under
another name before reopening it. **Delete → Move** gives you
[30 days to restore a local note](notepad-history.md).

Notes support up to 2 MiB of UTF-8 plain text each. They stay in
`$XDG_DATA_HOME/hyprshelld/notepadd/notes.sqlite3`, usually under
`~/.local/share/`. The library includes offline Nextcloud and Fastmail
copies, including downloaded Fastmail originals. It is
private to your user account and unencrypted. Turning off draft recovery
leaves it intact.

[Back up the library](notepad-backups.md) · [Check Scratch Pad storage](notepad-files.md#control-local-storage)
