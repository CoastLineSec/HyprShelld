# Print or export a PDF

[User guide](../index.md) · [Notepadd](../notepadd.md)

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
