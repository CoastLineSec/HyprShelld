# Notepadd

[User guide](index.md) · [Files](files.md) · [Appearance](appearance.md#choose-a-control-style)

Open **Notepadd** from the launcher. To edit an existing document in
[Files](files.md), select the file and choose **Open with… → Notepadd**.
This keeps your preferred text editor unchanged. If Notepadd is unavailable,
check **Settings → Components → Shell Applications**.

You can also open a file from a terminal in your HyprShelld session.

```sh
hyprshelld-notepadd -- "Field notes.txt"
```

## Work with tabs

Select **+** to start a blank document or **Open** to choose a file.
Opening a file again selects its existing tab, keeping edits and undo
history. A dot marks each tab with unsaved changes. Hover over a named tab
to see its location. You can have up to 24 document tabs plus the Scratch Pad.

**Wrap** fits long lines to the window without inserting newlines. The status
bar shows the cursor position and live counts. Wider windows also show the
encoding and line endings.

| Action | Shortcut |
| --- | --- |
| New tab | Ctrl+N or Ctrl+T |
| Open a file | Ctrl+O |
| Open Scratch Pad | Ctrl+Shift+P |
| Show or hide Notes | Ctrl+Shift+L |
| New note | Ctrl+Shift+N |
| Save to Notes | Ctrl+Alt+S |
| Search notes | Ctrl+Shift+F |
| Enter or leave Focus | F11 |
| Zoom in / out | Ctrl+Plus or Ctrl+= / Ctrl+Minus |
| Reset zoom | Ctrl+0 |
| Toggle Markdown preview for this tab | F8 |
| Toggle Code Mode for this tab | F9 |
| Go to Line in Code Mode | Ctrl+G |
| Indent / unindent in Code Mode | Tab / Shift+Tab |
| Save / Save As | Ctrl+S / Ctrl+Shift+S |
| Print preview and PDF export | Ctrl+P |
| Undo / redo | Ctrl+Z / Ctrl+Shift+Z |
| Document statistics | Ctrl+Shift+I |
| Spelling settings | F7 |
| Suggestions for the word at the cursor | Shift+F10 or Menu |
| Find | Ctrl+F |
| Find and Replace | Ctrl+H |
| Next / previous match | F3 / Shift+F3 |
| Close Find | Esc |
| Preferences | Ctrl+, |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab |
| Close tab / quit | Ctrl+W / Ctrl+Q |

## Adjust the editor

Choose **Preferences → Appearance…**. Select **Regular text** or **Code Mode**
to adjust the font, size, line spacing and wrapping for that mode. Switch
between the two to preview both before choosing **Apply**. **Cancel** leaves
your settings unchanged. **Reset mode** restores the selected mode's defaults
when you apply.

| Setting | Regular text | Code Mode |
| --- | --- | --- |
| Default font | Desktop font | Monospace |
| Size | 16 px | 16 px |
| Line spacing | 100% | 100% |
| Wrap long lines | On | Off |

Choose an installed font, a size from 10 to 40 pixels and spacing from 100%
to 200%. If a font becomes unavailable, Notepadd uses the default for that
mode and keeps your choice. The toolbar's **Wrap** button also saves the
setting for the current mode. Both sets of preferences apply to all tabs,
including Scratch Pad, and persist after a restart. They leave the document
contents, selection and undo history intact.

### Zoom temporarily

Hold **Ctrl** and scroll the mouse wheel over the editor. You can also use
**Ctrl+Plus** or **Ctrl+=** to enlarge the text and **Ctrl+Minus** to shrink
it. Zoom runs from 50% to 200% in steps of 10%. It applies to the window
and leaves the saved font sizes unchanged. Press **Ctrl+0**, click the zoom
percentage when visible, or restart Notepadd to return to 100%.

### Write without distractions

Choose **Focus** on the toolbar or press **F11**. Regular text moves into a
centered column. Code Mode keeps the available width and its line numbers.
The sidebar, tabs, image strip and status bar hide while you write.
Keyboard shortcuts still work, and storage warnings remain visible.

Choose **Exit Focus**, press **F11** again or press **Esc** to return.
If Find is open, the first **Esc** dismisses Find. Opening Notes also
leaves Focus.

## Check spelling

Notepadd checks the active tab locally as you type. It underlines unfamiliar
words and leaves the text unchanged until you choose a correction. The checker
skips web links, email addresses and identifiers containing numbers or underscores.

1. Right-click an underlined word, or put the cursor in it and press
   **Shift+F10** or the **Menu** key.
2. Choose a suggestion to replace that occurrence. Press **Ctrl+Z** to undo.
   Read-only notes cannot be corrected.
3. For a word you want to keep, choose **Ignore in This Tab** to skip that
   spelling until you close the tab or change languages. Use **Check ignored
   words again** in Spelling to clear this tab's list.
4. To keep a word across restarts, choose **Add to Dictionary…** and confirm
   with **Add**. This saves the word to the selected language's personal
   dictionary on this computer. Other apps using the same dictionary can
   recognize it too.

Press **F7** or open **Preferences → Spelling…**. **Check spelling as I type**
is on by default. **Also check in Code Mode** is off by default. Choose
**Apply** to save changes or **Defaults** followed by **Apply** to restore
the original settings. Resetting preferences keeps your personal dictionary.

**Automatic** looks for a local dictionary matching the system language.
Choose a specific installed language if the automatic choice is unavailable
or you write in a different language. On Arch Linux, for example, install
`hunspell` and `hunspell-en_us` for US English, then restart Notepadd.
The language and checking preferences are independent of Emaild.

For responsiveness, Notepadd skips words longer than 64 UTF-16 units and
marks up to 5,000 spelling issues at once. If Spelling reports a partial
check, correct or ignore marked words to reveal more.

## Check document statistics

Click the counts in the status bar or press **Ctrl+Shift+I**. You can also
open **Preferences → Statistics…**. The **Document** column covers the
active tab. Select text in the editor to compare it with the full document
in the **Selection** column. The status bar follows your selection until
you clear it. This works in Code Mode, saved notes and Scratch Pad too.

Check the figures you want in the status bar, then choose **Apply**.
Words and characters start on. You can also show lines, paragraphs and
estimated reading time. Clear every checkbox to hide the counts. **Defaults**
followed by **Apply** restores the original indicators and reading speed.
These choices apply across tabs and persist after restarting Notepadd.

- **Words** use Unicode word boundaries and include segments containing
  letters or numbers. The count is approximate for languages without spaces.
- **Characters** follow the editor’s cursor boundaries, including spaces,
  tabs and line breaks. A letter and its combining accent count as one.
- **Lines** count hard line breaks plus one. An empty tab has one line.
  Wrapping does not change the count.
- **Paragraphs** count groups of nonblank lines. A blank line or a line
  containing only whitespace separates two paragraphs.
- **Reading time** estimates how long the words take to read at 200 words
  per minute by default. Set **Words per minute** from 50 to 1,000 to
  change the estimate.

Only the text in the editor is counted. Attached pictures and captions
are excluded. In narrow windows, the status bar may abbreviate counts or
show **Stats**. The shortcut always opens the full breakdown.

## Find and replace text

Press **Ctrl+F** to search the current tab or **Ctrl+H** to show both fields.
The counter shows the current match and total. **Enter** in Find or **F3**
goes to the next match. **Shift+F3** goes back. Both wrap around. Press
**Esc** to return to the editor. In a short window, closing Find also
brings back the file toolbar.

- **Aa** matches case by default. Turn it off to find both `Trail` and `trail`.
- **Word** matches whole words. Searching for `trail` skips `trailhead`.
- **Selection** limits the search to text selected before opening Find.
  A short, single-line selection fills in the literal search term. Choose
  **Selection** to restrict the range too. A selection spanning multiple
  lines or longer than 256 UTF-16 units starts with **Selection** on.
  Moving between matches keeps the original range. If a replacement outside
  this mode overwrites the range, select text again before reopening Find.
- **`.*`** turns on regular expressions. With it off, both fields use literal text.

**Replace** changes the current match and moves to the next. If no match
is selected, it first selects one. **Replace All** changes every match in
the search range. Leave the replacement empty to delete matching text.
Press **Ctrl+Z** once to undo the entire batch. Files still need **Save**.
Saved notes and Scratch Pad keep their normal autosave behavior. You can
search a read-only note.

For example, enable **`.*`** and find `walk\((\d+)\)`. Replace with
`hike($1)` to turn `walk(12)` into `hike(12)`. Patterns use PCRE2 with
Unicode and multiline anchors. In the replacement, `$0` inserts the whole
match, `$1` through `$99` insert captured groups, `$$` inserts a dollar
sign, `\\` inserts a backslash, `\n` starts a line and `\t` inserts a tab.

Notepadd highlights the first 5,000 matches. The count, navigation and
Replace All include later matches too. Matches with no visible characters
have no background to highlight. Invalid patterns, unknown capture numbers,
overly expensive searches and replacements exceeding the 2 MiB limit
leave the text unchanged. Simplify the pattern or narrow the selection.

## Preview Markdown

Choose **Markdown** (**MD** in a small window) or press **F8**. Each tab
has its own preview. Type on the left and read the formatted result on the
right. Narrow windows put the preview below the editor. Scrolling either
pane moves the other by the same fraction of the document. Press **F8**
again or use **×** in the preview to close it. Saving keeps your source
text, including Markdown punctuation.

Use headings, emphasis, links, lists, quotes, tables and fenced code. For
example, type this in a blank tab.

````markdown
# Weekend on the coast

- [x] Pack binoculars
- [ ] Charge the camera

| Stop | Time |
| --- | ---: |
| Inlet | 08:15 |
| Lighthouse | 10:30 |

```python
def minutes(km, pace=4):
    return round(km / pace * 60)
```
````

Edit `[ ]` and `[x]` in the source to change a task. A language name on
the opening fence enables syntax colors for recognized languages. Code
Mode works independently with **F9**.

The preview shows raw HTML as text and image descriptions in brackets.
It loads neither local pictures nor remote images. Web links ask before
opening your browser. Other destinations are inactive. Exported PDFs can
contain web links, which your PDF reader handles.

Preview supports up to 256 KiB of Markdown. Very long paragraphs, deeply
nested structures or large lists and tables may exceed layout limits.
The source stays editable. You can print a smaller selection or turn off
**Render Markdown** to print the source.

## Edit code

Press **F9** or choose **Code Mode** beside the tabs. Use the same control
to return to plain text. Each tab, including Scratch Pad, switches independently.
The text, selection, cursor and undo history stay in place. Documents open in
plain text. Code Mode starts with wrapping off unless you have saved a
[wrapping preference](#adjust-the-editor) for code.

Use **Ctrl+G** or click the line and column in the status bar to jump to a
line. Wrapped lines keep one number. The current line is shaded. Place the
cursor beside a parenthesis, bracket or brace to see its matching partner.

### Choose a language and indentation

Click the language in the status bar. **Automatic** uses the filename to
choose syntax highlighting. For snippets and Scratch Pad, select a language
such as Python or C++. **Plain Text** leaves the code controls available
without syntax coloring. Notepadd does not run the code.

Set **Tab width** from 1 to 8, choose spaces or tabs and turn **Auto-indent
new lines** on or off. These settings apply to all code tabs and persist
across restarts. You can also reach them through **Preferences → Code Mode…**.
Choose **Defaults** and **Apply** to restore four spaces and automatic
indentation. Changing preferences leaves existing whitespace intact.

With automatic indentation on, **Enter** continues the current indentation
and adds a level after an opening bracket or a Python colon. Select several
lines and use **Tab** or **Shift+Tab** to shift them together. **Ctrl+Z**
undoes the whole operation.

For responsiveness, highlighting skips individual lines longer than 16,384
UTF-16 units. Bracket matching stops at an oversized line, 512 lines or
32,768 UTF-16 units. These limits leave the text available for editing.

## Keep a quick note

Choose **Scratch Pad** or press **Ctrl+Shift+P** to open your shared note.
The optional [bar widget](bar.md#jot-down-a-note) and Notepadd show the
same text on every display. You can close the tab or restart the computer
and come back to the note later.

- **Save As…** or **Ctrl+S** turns the note into a file. The tab stays
  open on the saved file and the pad empties. Canceling the picker keeps
  the note. If all 24 document tabs are in use, close one before saving.
- **Notes → Save to Notes** moves the text into a named local note.
  The pad clears on every monitor after the note is saved. Canceling keeps
  the pad as it was.
- **Clear** asks for confirmation before emptying the pad everywhere.
- If another view changes the note during a save or clear, check the latest
  text before trying again. If you see a conflict, copy any edits you want
  to keep into a separate document before choosing **Reload**.

The pad saves up to 2 MiB of UTF-8 text in the `scratch-pad` subfolder of
Notepadd’s [local storage](#control-local-storage). It stays local and
unencrypted, even when **Recover unsaved drafts** is off. Wait for **Saved
locally** before shutting down. If saving fails, keep a copy of the text,
check free space and permissions, then choose **Retry**.

## Organize local notes

Choose **Notes** beside the tabs. Under **On This Computer**, choose **New
Note**, enter a title and press **Enter**. Start typing in the editor.
Notepadd saves the note automatically even if draft recovery is off.
Wait for **Saved locally** or press **Ctrl+S** before shutting down.
Closing a tab leaves the note in the sidebar. On narrow windows, opening
a note returns you to the editor.

- **Search notes** looks through the selected collection. Press **Enter**
  to open the first match. **Ctrl+F** still searches just the active tab.
- **Organize** assigns a folder and tags. **Filters** narrows the list
  and changes its order.
- **Pin** keeps a note above unpinned notes in every sort order. **Rename**
  changes the title without changing the text. Notes can share a title.
- **Delete → Move** closes the tab and moves the local note to
  **Recently Deleted** for 30 days.

To keep existing text, choose **Save to Notes** and confirm the title.
An untitled draft becomes a note in the same tab. For a named file, a
new tab opens with an independent copy including any unsaved edits.
The original tab keeps its edits and the file on disk stays unchanged.
**Save As…** on a saved note writes a file and switches that tab to the file.

If a note cannot save, keep the tab open. Check free space and permissions,
then choose **Retry**. If another session changed or deleted the note,
use **Save to Notes** to preserve your version as a new note, or **Save As…**
to keep a separate file. Reopen the original to review its latest version.

Notes support up to 2 MiB of UTF-8 plain text each. They stay in
`$XDG_DATA_HOME/hyprshelld/notepadd/notes.sqlite3`, usually under
`~/.local/share/`. The library includes offline Nextcloud and Fastmail
copies, including downloaded Fastmail originals. It is
private to your user account and unencrypted. Turning off draft recovery
leaves it intact.

### Compare and restore earlier versions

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

Notepadd keeps the previous content whenever a save changes a local
note's title, text or pictures. A restore keeps its current pin, folder,
tags and any retained original Fastmail message. Changing the pin or
organizing a note alone does not create another version. History stays
in the local, unencrypted note database. It excludes active account
collections, Scratch Pad, ordinary files and drafts. A note you
**Keep Locally** starts building history with its next local edit.

### Set history limits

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

### Back up and restore local notes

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

### Restore a deleted note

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
[Nextcloud](#sync-with-nextcloud) and [Fastmail](#use-fastmail-notes).

### File notes and find them again

Choose **Organize** on a note, pick a folder or choose **New**, then
choose **Save**. Each note can belong to one folder. Choose **Unfiled**
to take it out. Use **Tags** for topics that overlap folders. Type
`Travel, Hike` or choose **Add existing tag…**. The leading `#` is optional.
Duplicate tags count once. You can use up to 16 tags per note and up to
48 characters per name. Avoid commas, line breaks and the name `*`.

Folders and tags stay on this computer, separately for **On This Computer**
and each account. Organizing a Nextcloud or Fastmail note leaves the
provider copy unchanged, even for read-only notes. **Keep Locally** brings
the folder and tags along with each retained note.

- Use **Search notes** to find a phrase in a title, saved text, folder,
  tag or saved picture caption. Capitalization is ignored. For example,
  search for `#Hike` or `sunrise`. When only a caption matches, the result
  shows that caption. Search does not read text inside pictures.
- In **Filters**, combine a folder, a tag and **With pictures only**, then
  choose **Apply**. This works alongside the search field. The picture
  filter includes embedded pictures in downloaded Fastmail originals.
- **Sort** orders notes by their last update (newest or oldest first)
  or by title (A–Z or Z–A). Notepadd remembers the order across collections
  and restarts. Filters clear when you switch collections or restart.
- **Clear** below the search field removes the filters and keeps the search
  and sort order. **Filters → Reset → Apply** also restores newest first.
- Creating a note in the filtered collection gives it the selected folder
  and tag. The search and picture filter clear so you can see your new note.
- To rename or remove a folder or tag throughout the collection, select it
  in **Filters** and choose **Edit** beside it. Confirming **Remove** keeps
  every note. Empty folders remain available until removed. Tags disappear
  when the last note using them is untagged.

### Add pictures to a local note

Open a saved note under **On This Computer**. You can paste a copied picture
with **Ctrl+V** in the editor, click **Paste Image**, drop pictures onto the
note, or choose **+ Add Images** to select one or more files. The buttons
may shorten to **Paste** and **+ Add**. Pasting an image keeps any selected
text intact. Pictures appear in a strip below the text, including in Code Mode.

Wait for **Saved locally**. Notepadd stores a copy in the note library and
restores it when you reopen the note, even if you move the source file or
turn off draft recovery. Files retain their original bytes and metadata.
Clipboard pictures supplied as pixels are stored as PNG.

- Click a thumbnail or focus it and press **Enter** to
  [zoom, copy or save the picture](#enlarge-copy-or-save-an-embedded-picture).
- Choose **×** on a picture or focus it and press **Delete**. Confirm
  **Remove** to delete only that copy. The source file stays intact.
- **Save Text…** and **Save to Notes** copy only the text. Pictures stay
  in the original local note. Notepadd does not upload them to your accounts.

Use static PNG or JPEG files, or static WebP where supported. Choose regular
local files outside Secret Folder. A note holds up to 16 pictures, with a
limit of 8 MiB each and 32 MiB total. Each picture can have up to 16 million
pixels and be at most 8192 pixels on either side. If any file in a selection
fails, the whole selection is left out. Correct the problem and try again.

### Organize pictures and add captions

Drag a thumbnail to its new position. Hold it near either end of the strip
to scroll. Press **Esc** while dragging to cancel. To use the keyboard,
focus a thumbnail with **Tab**.

| Action | Keys |
| --- | --- |
| Focus the previous or next picture | **←** or **→** |
| Focus the first or last picture | **Home** or **End** |
| Move the focused picture | **Ctrl+←** or **Ctrl+→** |
| Move it to the beginning or end | **Ctrl+Home** or **Ctrl+End** |
| Open the focused picture | **Enter** |

In the viewer, choose **Add Caption** or **Edit Caption**, or press **F2**.
On a narrow window the button reads **Caption**. Type one line and press
**Enter** or choose **Save**. Save an empty field to clear the caption.
**Esc** cancels the edit. The field holds up to 240 characters. Some emoji
use two spaces in that limit.

The order and saved captions stay with the local note when you reopen it.
Each picture has its own caption, even if you added the same file twice.
The original files stay unchanged.

### Export all pictures from a local note

Choose **Export All…** (**Export…** on narrow windows) and pick a local
destination. Notepadd creates a **Note Images** folder inside it. If that
name is taken, it tries **Note Images (2)** and so on. The files are numbered
in strip order, starting with `image-01`, and keep their original formats.

The export contains the pictures alone. Captions and note text stay in
Notepadd. Original files can include location data and other metadata.
If a picture is unreadable or the destination cannot hold the full set,
Notepadd reports the problem. Check free space and permissions before retrying.

## Sync with Nextcloud

1. [Turn on Notes](online-accounts.md#turn-on-nextcloud-notes) for a saved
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

### Recover changes or stop syncing

- If access is denied, keep the pending copy. Check **Settings → Online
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

## Use Fastmail Notes

1. [Turn on Fastmail Notes](online-accounts.md#turn-on-fastmail-notes)
   for your Fastmail IMAP account. In **Notes**, select the account above
   **Search notes**. Choose **Sync** to check for changes now.
2. Open a downloaded note and choose **View Original** to read it with
   formatting and embedded pictures. This works offline, including for
   local copies that still have their original. Press **Esc** or choose
   **Back to Text** or **Back to Draft** to continue editing.
3. Use **Save Original** to keep the complete downloaded message, including
   formatting and attachments, as a new `.eml` file. Choose an unused
   filename. **Save As…** saves plain text.
4. Edit a note or choose **New Note**. Notepadd autosaves your work as a
   **Local draft**. **Publish to Fastmail** adds a new note. **Publish Text
   Copy** adds your edited text as a separate note and leaves the original
   on Fastmail. Rename the draft first if you want distinct titles.

The preview is read-only. It shows the downloaded version even while you
edit a separate text draft. You can select and copy text. Headings, lists,
bold, italics and other common formatting are supported. Layout and colors
can differ from the original. Links are inactive and remote images stay
blocked.

Static PNG and JPEG pictures appear in the note. Some static WebP images
also work when Qt has WebP support. Pictures without a position in the
text appear below it. An unavailable picture or a note too complex to
preview can still be kept with **Save Original**. Edits and publication
are text only.

Use Fastmail to pin or delete server notes. Deleting an unpublished draft
in the Fastmail collection permanently removes that local draft.

If both copies changed, the Fastmail version stays in the account. Look for
your edits under **On This Computer** with **(conflict)** in the title.
The local copy keeps its downloaded original. If a previously downloaded
note disappears from the server list, Notepadd keeps a local copy.

**Unconfirmed** means an upload may have reached Fastmail. Choose **Sync**
to check for the new note by its identifier. Notepadd never resends it
automatically. If it stays unconfirmed, choose **Keep Locally** and check
Fastmail before publishing again.

After disconnecting an account, **Keep Locally** retains the downloaded
originals and drafts. **Remove Copies** permanently removes them from this
computer. Neither action removes server notes.

### Enlarge, copy or save an embedded picture

In a local note, use the picture strip. For a Fastmail note, choose
**View Original** first. Click a picture or focus it with **Tab** and
press **Enter**. The toolbar shows the image format and pixel dimensions.

| Action | Controls |
| --- | --- |
| Browse pictures | Use the previous and next buttons, or **Page Up** and **Page Down**. In **Fit**, the left and right arrow keys also switch pictures while the image has focus. |
| Zoom in or out | Scroll over the picture or use **+** and **−**. Zoom goes up to 800%. |
| See the entire picture | Choose **Fit** or press **Ctrl+0**. |
| See actual size | Choose **100%** or press **Ctrl+1**. Double-click to switch between Fit and actual size. |
| Move around a zoomed picture | Drag the picture or use the arrow keys while the image has focus. |
| Copy | Choose **Copy Image** or press **Ctrl+C**. |
| Save | Choose **Save Image…** or press **Ctrl+S** and select a new local filename in the original format. Existing files are left untouched. |
| Return to the note | Choose **Done** or press **Esc**. |

Zoom and pan affect only the view. Saving writes the exact embedded file,
including any location data or other metadata. Copy offers the original
image format and full-resolution pixels. The app you paste into decides
which version it uses. Use Save when you need an exact copy.

The integration recognizes Apple mail notes with a UUID in the Notes
mailbox. The limit is 10,000 records, 8 MiB per original message, 2 MiB
of UTF-8 text and 120 characters per title. Keep the server copy of any
unsupported note. The local cache is private to your user and unencrypted.

## Print or export a PDF

Choose **Print…** or press **Ctrl+P**, including in Focus. The preview
uses the current editor text, including unsaved edits. If you highlighted
text first, **Selection only** starts on. Turn it off to include the whole
document. Pictures and the original rich formatting stay in the note.

- **Render Markdown** starts on if the tab's Markdown preview is open.
  Toggle it to choose formatted output or source text. A selection is
  rendered on its own, so include opening and closing code fences.
- Use the arrows to check each page. The zoom buttons and **Fit** change
  only the preview. Printing and export include every page in that preview.
- In **Page setup**, choose A4, Letter, Legal or A5, portrait or landscape,
  and set each margin from 0 to 50 mm. On a narrow window switch between
  **Page setup** and **Preview** at the top.
- Enter a header or footer to repeat it on each page. Long labels are
  shortened to fit. **Show page numbers** adds the page and total at the
  bottom right. **Reset page setup** restores A4 portrait, 15 mm margins,
  blank labels and page numbers. Closing the preview clears both labels.
- Output uses the font, size and line spacing for the current editing mode.
  Long lines wrap to the paper width regardless of editor zoom and wrapping.
  In **Code Mode**, syntax colors are adjusted for light paper. Turn on
  **Show code line numbers** to keep the original line numbers, including
  for a selection. Wrapped continuations share one number.

Choose **Export PDF…** to save a local copy. Notepadd adds `.pdf` when
needed. For an existing file, check the destination and choose **Replace**
or **Cancel**. If the file changed during confirmation, choose the
destination again. Use a separate filename outside the Secret Folder and
Notepadd storage. Export leaves the open tab and its unsaved edits intact.

To print, choose **Print…** in the preview, select a configured CUPS
printer, set 1–99 copies and choose **Print**. A job number means the
queue accepted the document. If delivery is uncertain, check the queue
before printing again. Choose **Refresh** to list printers again. Preview
and PDF export work without a running print service.

If the text changes while previewing, reopen the preview. For output over
1,000 pages or 64 MiB, print smaller selections.

## Save and close

**Save** asks for a destination the first time you save a new tab.
**Save As…** writes a copy and switches the tab to that location. Confirm
before replacing an existing file. If another tab already has that file
open, choose a different destination. If the destination changed or was
removed while the confirmation was open, Notepadd leaves your edits in
the tab and asks you to review the destination again. This also applies
when you save the Scratch Pad.

If another program changed or removed the original file, your edits stay
in the tab. Use **Save As…** to keep them in a separate file, then close
and reopen the original to inspect the other version.

When quitting, review each modified tab. **Cancel** leaves all tabs open,
including those marked for discard. Files already saved remain saved.
Saving, discarding, or undoing back to the original text removes that tab’s
recovery copy.

## Recover unsaved edits

**Recover unsaved drafts** is on by default. Notepadd keeps a private local
copy of changed tabs, including untitled ones. A draft is separate from the
file you opened. Only **Save** or **Save As…** changes a file.

Notepadd backs up edits after about half a second of inactivity, every
three seconds while you keep typing, and when you switch away from the app.
**Draft saved locally** means the copy is up to date. The tab’s dot stays
until you save the file or undo your changes. A sudden interruption can lose
edits made since the last completed backup.

Open Notepadd after an interruption to resume the tabs marked **Recovered
draft**. If the original changed, disappeared or has another draft, choose
**Save As…** and give the recovered version a different name. The original
stays intact.

If a backup fails, keep the editor open. Check available space and permissions,
close another running session of Notepadd if needed, then choose **Retry**.
You can also save a separate file. Recovery accepts up to 4 MiB of UTF-8 text
per tab so you can trim a large paste before saving to the normal 2 MiB limit.

### Control local storage

Open **Preferences** with the gear or **Ctrl+,**. Clear **Recover unsaved
drafts** and confirm **Turn Off** to remove stored recovery copies. Open
edits stay in memory. To resume automatic backups, select the option and
choose **Turn On**.

Draft text and original paths stay in `$XDG_STATE_HOME/hyprshelld/notepadd/`
(usually `~/.local/state/hyprshelld/notepadd/`). Only your user account has
ordinary file access. Notepadd does not encrypt these copies or upload them.
For sensitive work, turn off recovery before typing.

## Supported files

Use local UTF-8 text files up to 2 MiB with either LF or CRLF line endings.
Saving preserves the original line endings, final newline and UTF-8 signature
when present. Files with mixed line endings, binary characters, or other
encodings cannot be opened. The editor also rejects the reserved text frame
markers U+FDD0 and U+FDD1 to prevent them from becoming line breaks.
Symbolic links, network locations and the Files
Secret Folder are excluded. Use **Save As…** for read-only files and files
with multiple hard links.
