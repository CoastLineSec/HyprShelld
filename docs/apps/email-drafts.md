# Find a draft or recover changes

[User guide](../index.md) · [Emaild](../emaild.md)

## Find and organize drafts

Press **Ctrl+F** in **Local drafts** and type part of a subject, recipient
or attachment filename. Search checks the entire selected account, including
**To**, **Cc** and **Bcc**. The list keeps Cc and Bcc private. Search ignores
case and treats characters such as `%` and `_` literally. Message bodies and
file contents are excluded. Press **Escape** in the search field to clear it.

Combine **Recovered** and **Attachments** to find interrupted drafts with
files. Click a filter again to clear it. **Last modified** shows the most
recent edits first. Choose **Date created** to see the newest drafts first
and display their creation times. For older drafts, Emaild uses the earliest
saved revision still available, falling back to the last edit time.

Use **Next** and **Previous** to move through pages of up to 50 drafts.
Choose **Select** and check individual drafts, or choose **Select page**.
You can still open a draft by clicking its subject. Returning from the editor
keeps your search, filters, order and page. Checks stay with drafts still
on that page, including your own saved edit. Changing pages, search terms,
filters, sort order or accounts clears the selection.

With the list focused, use the arrow keys to move, **Enter** to open,
**Ctrl+A** to select the page and **Space** to toggle a check in selection
mode. **Escape** leaves selection mode. Choose **Discard** or press
**Delete** to review the count and account. **Cancel** has focus first.
Confirming permanently removes the selected drafts, their saved revisions
and the attached copies. Original files are unaffected. If a selected draft
changed elsewhere or disappeared, Emaild cancels the whole operation. Choose
**Retry** to reload the list and review your selection.

## Duplicate a draft

In a nonempty draft, choose **More → Duplicate draft** or press **Ctrl+D**.
Emaild finishes saving your latest edits, then opens **Draft copy** in the
same account. Both drafts keep the same subject, message, To, Cc, Bcc and
attached files. You can edit or discard either one independently. Duplicating
an untouched recovered draft leaves the original marked **Recovered**.

If Emaild cannot confirm creation, the original stays open. Check **Local
drafts** before trying again in case the copy was saved.

## Recover your work

After an unexpected exit, reopen the same account and look for **Recovered**.
Open the draft to review the sender, message and attachments from the last
completed autosave. Changes after that save, including files still being copied, may
be missing. **Save and close** clears the recovery marker.

Changing your default does not change an existing draft. When its saved
address becomes unavailable, the editor keeps that address visible with
a warning. You can keep editing, sync again or explicitly choose another
address. Choose an available address before duplicating such a draft.
Drafts saved before address selection became available keep their original
account without an assigned alias.

If saving fails, keep the editor open. Correct any reported field or storage
problem and try again. If a newer revision exists, **Save a copy** preserves
your text and attachments separately. If Emaild loses access to the account, the editor
becomes read-only. Copy your unsaved text before leaving if access cannot be
restored. **Leave editor** asks before dropping unsaved changes and keeps
any copy already saved. A draft never moves to a different account on its own.

[Export a draft as a file](email-export.md) · [Start another draft](email-compose.md)
