# Read and publish Fastmail Notes

[User guide](../index.md) · [Notepadd](../notepadd.md)

1. [Turn on Fastmail Notes](../accounts/notes.md#turn-on-fastmail-notes)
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

## Enlarge, copy or save an embedded picture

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
