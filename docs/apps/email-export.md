# Open and save email files

[User guide](../index.md) · [Emaild](../emaild.md)

## Export a draft as an email file

1. Choose **More → Export .eml…** or press **Ctrl+Shift+E**. Complete or
   remove any unfinished **To** or **Cc** addresses first. You can leave
   both fields empty.
2. Review the subject, visible recipients and attachment count. **Bcc stays
   private** in the local draft. The file includes the plain-text message,
   any formatted version and all attached copies. Replies can also include conversation IDs.
   Check these details before sharing the file.
3. Select **Choose location…** and pick a local folder and filename. Emaild
   suggests a name based on the subject and adds `.eml` if needed.
4. If the name is taken, **Keep both** creates a numbered copy, such as
   `Field notes (2).eml`. **Replace** overwrites the existing regular file
   after confirmation. **Cancel** leaves it untouched.

Open the file in an email application that supports `.eml`. It is marked
as an unsent draft. Depending on the application, it may open in a message
viewer or an editor. Emaild leaves the sender unset. Exporting never sends
mail or changes the local draft.

## Open an email file

Choose **Open .eml…** (**Open…** in a narrow window), press **Ctrl+O** or
drop one local `.eml` file onto the main Emaild window. In the draft editor,
dropping a file attaches it to the draft. Finish editing first if you want
to preview another message.

You can also choose **Open With → Emaild** in a file manager or give Emaild
one filename in a terminal.

```sh
hyprshelld-email "Field notes.eml"
```

You can preview a file without an active mail account. The preview uses the
same [formatted and plain-text views](email-reading.md) as the inbox. Select
an attachment to preview it or save a copy. **Close** or **Escape** leaves
your drafts alone.

## Make an editable copy

1. Check the subject, visible recipients and attachments. The sender shown in
   the file is for reference only. Emaild ignores any **Bcc** header.
2. Under **Save to**, choose an active Emaild account. If none is available,
   close the preview and [enable an account](../emaild.md#give-an-account-access).
3. Choose **Import as draft**. Emaild saves a new local copy and opens it for
   editing. A shortened preview still imports the full plain text. For HTML-only
   mail, the draft uses the extracted text. Formatting stays in the preview.
   The original file stays unchanged. Nothing is sent.

The file must be a regular local file up to **40 MiB** with a readable plain
or HTML body. The [draft attachment limits](email-attachments.md#attach-files-to-a-draft) also apply.
Encrypted messages, incomplete files and attachments with
unsafe names cannot be imported. If a save cannot be confirmed, check
**Local drafts** before trying again.
