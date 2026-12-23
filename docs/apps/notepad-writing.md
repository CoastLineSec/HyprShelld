# Write comfortably

[User guide](../index.md) · [Notepadd](../notepadd.md)

## Adjust the editor

1. Open **Preferences → Appearance…**. Select **Regular text** or **Code Mode**.
2. Pick a font, size (10–40 px), spacing (100–200%) and wrapping. Switch
   between modes to compare the live previews.
3. Choose **Apply**. The change follows that mode in every tab, including
   Scratch Pad. To go back, select **Reset mode → Apply**.

| Setting | Regular text | Code Mode |
| --- | --- | --- |
| Default font | Desktop font | Monospace |
| Size | 16 px | 16 px |
| Line spacing | 100% | 100% |
| Wrap long lines | On | Off |

If a font goes missing, Notepadd uses the default and remembers your choice.
**Wrap** on the toolbar also saves the current mode’s setting.

## Zoom temporarily

Hold **Ctrl** and scroll in the editor, or use **Ctrl+Plus**, **Ctrl+=** or
**Ctrl+Minus**. Each step changes the window zoom by 10% between 50% and
200%. **Ctrl+0**, clicking the percentage or restarting brings it back to 100%.

## Write without distractions

**F11** opens **Focus**. Regular text moves to a centered column. Code
keeps the full width and line numbers. Storage warnings and shortcuts still
work. Press **F11** again, **Esc** or open Notes to leave. If Find is open,
the first **Esc** dismisses Find.

## Check spelling

Press **F7** to open **Spelling**. Choose an installed language or let
**Automatic** look for the system language. On Arch Linux, US English
requires `hunspell` and `hunspell-en_us`. Restart Notepadd after installation.
Choose **Apply** to save. Spell checking starts on for regular text and off for code.

Right-click an underlined word or press **Shift+F10** with the cursor in it.

| Choose | Effect |
| --- | --- |
| A suggestion | Replace this occurrence in editable text. Undo with **Ctrl+Z**. |
| **Ignore in This Tab** | Skip until you close the tab, switch languages or select **Check ignored words again**. |
| **Add to Dictionary… → Add** | Save locally for this language. Other apps using the same dictionary can recognize the word. Resetting preferences keeps it. |

Local checks skip links, email addresses, identifiers with numbers or
underscores and words over 64 UTF-16 units. If a check is partial, work
through the first 5,000 marks to reveal more.

## Check document statistics

Select a passage and press **Ctrl+Shift+I** to compare **Selection** with
**Document**. Click the status bar counts to open the same view. Choose the
indicators to keep and select **Apply**. Clearing every box hides the counts.

- **Words** and **characters** start on. Words use Unicode boundaries. Counts
  for languages without spaces are approximate. Characters include spaces,
  tabs and line breaks. A letter and its combining accent count as one.
- **Lines** count hard breaks plus one. **Paragraphs** count groups of
  nonblank lines. Wrapping leaves both unchanged.
- **Reading time** starts at 200 words per minute. Choose from 50 to 1,000.

The totals cover editor text. Pictures and captions are excluded.
