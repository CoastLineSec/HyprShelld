# Edit files and recover drafts

[User guide](../index.md) · [Notepadd](../notepadd.md)

Press **Ctrl+O** or choose **Open**. A file already open returns to its tab
with edits and undo history intact. A dot marks unsaved changes. Hover over
a named tab for its path. You can have 24 documents plus Scratch Pad.

To open a file from a terminal, pass its path after `--`.

```sh
hyprshelld-notepadd -- "Field notes.txt"
```

## Save and close

- **Ctrl+S** asks where to save a new document. **Ctrl+Shift+S** writes a
  copy and switches to that file. Check the name before confirming a replacement.
- If the destination changed or another tab has it open, choose another name.
  If another program changed or removed your original, save a separate copy
  before closing and reopening the original.
- On quit, review each changed tab. **Cancel** leaves all tabs open,
  including those marked for discard. Files already saved remain saved.

## Recover unsaved edits

1. Reopen Notepadd and look for **Recovered draft**.
2. Check the original file. If it changed, disappeared or has another draft,
   use **Save As…** to keep a separate file.
3. Save when ready. Saving, discarding or undoing back to the original
   removes the tab’s recovery copy.

Recovery starts on. Backups run after about half a second idle, every three
seconds while typing and when switching away. **Draft saved locally** means
the recovery copy is current. Your file changes only on save. An interruption
can lose edits made since the last backup.

Keep the editor open if a backup fails. Check space and permissions, close
any second session and choose **Retry**. Recovery accepts 4 MiB of UTF-8 per
tab so you can trim a large paste before saving to the normal 2 MiB limit.

## Control local storage

Open **Preferences** with the gear or **Ctrl+,**. Clear **Recover unsaved
drafts** and confirm **Turn Off** to remove stored recovery copies. Open
edits stay in memory. To resume automatic backups, select the option and
choose **Turn On**.

Draft text and original paths stay in `$XDG_STATE_HOME/hyprshelld/notepadd/`
(usually `~/.local/state/hyprshelld/notepadd/`). Only your user account has
ordinary file access. Notepadd does not encrypt these copies or upload them.
For sensitive work, turn off recovery before typing.

Scratch Pad saves up to 2 MiB of UTF-8 in the `scratch-pad` subfolder.
Scratch Pad and your [Notes library](notepad-library.md) keep saving even
with draft recovery off.

## Supported files

Use local UTF-8 text files up to 2 MiB with either LF or CRLF line endings.
Saving preserves the original line endings, final newline and UTF-8 signature
when present. Files with mixed line endings, binary characters, or other
encodings cannot be opened. The editor also rejects the reserved text frame
markers U+FDD0 and U+FDD1 to prevent them from becoming line breaks.
Symbolic links, network locations and the Files
Secret Folder are excluded. Use **Save As…** for read-only files and files
with multiple hard links.

## Keyboard shortcuts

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
