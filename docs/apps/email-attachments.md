# Attach files and save copies

[User guide](../index.md) · [Emaild](../emaild.md)

## Attach files to a draft

Select **Attach files** or drop files onto the editor. You can attach up to
**10 files** per draft, **10 MiB per file** and **25 MiB in total**. The editor
shows the combined size. If one file is too large, unavailable or invalid,
Emaild skips the entire selection and keeps the files already attached.
Choose regular local files. Folders, symbolic links and web addresses
are unsupported.

Select a filename to preview its saved content. Use the arrows to reach
files that don't fit across the editor. Emaild can preview PNG, JPEG and
WebP images when a suitable image reader is available, and up to 16 KiB of
UTF-8 text. It displays text literally.

For a single-event calendar file, see [invitation previews](email-calendar.md#review-a-calendar-invitation).
For PDFs, use the page arrows to view one page at a time. Previews are
static images. Password-protected documents, PDFs over 1,000 pages and
unusually large pages may have no preview. You can still save the whole
file, including when the preview is unavailable.

Emaild saves a copy with the draft. Wait for the autosave to finish or use
**Save and close** before moving or deleting an original. Later changes to
the original won't change the copy. Select **×** beside a file to remove
it from the draft. Removing a copy or discarding the draft leaves the
original untouched.

## Save attachments to a folder

To save one attachment, select its name, choose **Save as…** and pick a
filename and location. To save every attachment, choose **Save all…** in
the editor and pick a local folder. Either action leaves the draft intact.

If several attachments have the same name, Emaild numbers the copies, for
example `notes (2).txt`. If names already exist in the destination folder,
review the list before saving.

- **Keep both** preserves existing files and numbers the new copies.
- **Replace** or **Replace all** overwrites the listed files. This choice
  is unavailable if any listed item is a folder, link or special file.
- **Cancel** stops the entire selection before any files are written.

If a file changes while you decide, Emaild may ask you to choose the
destination again. If saving stops partway through a batch, check the
reported count and the destination folder. Completed files remain there.

After a successful save from a draft or a received message, use **Show in
Folder** to locate the saved copies. Email checks that the files are still
there and unchanged. A running file manager that handles desktop reveal
requests can select the actual filenames, including numbered copies.
Otherwise Email opens their folder with the default folder application.
This action never opens the attachment itself.

To attach a local file from [Files](../files.md), drag it into the open
draft and review the attachment list before sending.

## Attachment keyboard controls

| Where | Keys | Action |
| --- | --- | --- |
| Editor | **Tab** / **Shift+Tab** | Move between controls |
| Editor | **Ctrl+Shift+S** | Save all attachments |
| Attachment | **Left** / **Right**, **Home** / **End** | Move between files, or jump to the first or last |
| Attachment | **Enter** / **Delete** | Preview the file or remove it from the draft |
| Preview | **Ctrl+S** | Save a copy of the file |
| PDF preview | **Page Up** / **Page Down**, **Left** / **Right** | Change pages |
| PDF preview | **Home** / **End** | Jump to the first or last page |
| Preview or confirmation | **Escape** | Close the preview or cancel the pending choice |

To save a file from a received message, [download it first](email-downloads.md).
