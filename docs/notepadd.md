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
to see its location. You can have up to 24 tabs open.

**Wrap** fits long lines to the window without inserting newlines. The status
bar shows the cursor position, encoding and line endings. **Find** searches
for exact, case-sensitive text within the current document and wraps around.

| Action | Shortcut |
| --- | --- |
| New tab | Ctrl+N or Ctrl+T |
| Open a file | Ctrl+O |
| Save / Save As | Ctrl+S / Ctrl+Shift+S |
| Undo / redo | Ctrl+Z / Ctrl+Shift+Z |
| Find | Ctrl+F |
| Next / previous match | F3 / Shift+F3 |
| Close Find | Esc |
| Preferences | Ctrl+, |
| Next / previous tab | Ctrl+Tab / Ctrl+Shift+Tab |
| Close tab / quit | Ctrl+W / Ctrl+Q |

## Save and close

**Save** asks for a destination the first time you save a new tab.
**Save As…** writes a copy and switches the tab to that location. Confirm
before replacing an existing file. If another tab already has that file
open, choose a different destination.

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
encodings cannot be opened. Symbolic links, network locations and the Files
Secret Folder are excluded. Use **Save As…** for read-only files and files
with multiple hard links.
