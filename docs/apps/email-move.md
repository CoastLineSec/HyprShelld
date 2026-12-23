# Move, archive or restore messages

[User guide](../index.md) · [Emaild](../emaild.md)

1. Open a message or [select up to 100 on a page](email-flags.md).
2. Choose the folder icon, **Organize…** or **Ctrl+Shift+M**.
3. Pick an action. **Up** and **Down** move through the choices,
   **Enter** applies the highlighted one, and **Esc** cancels.

| Choose | Where mail goes |
| --- | --- |
| **Archive** | The account's Archive. Gmail removes the Inbox label and leaves other labels in place. |
| **Move to folder…** | A folder you choose in the same account. **Enter** in search immediately selects the first match. |
| **Move to Trash** | Trash or Deleted Items. Emaild offers no permanent deletion. Your provider can still empty Trash automatically. |
| **Restore to Inbox** | The original account’s Inbox. Use **Undo** to recover a different original folder immediately after moving. |

Combined mailboxes offer only choices shared by the selection. You can
archive or trash across accounts. To pick a specific folder, select mail
from one account. Sync the account if a folder is missing.

## Manage junk mail

Choose **Organize… → Mark as junk…**. Check how each account will handle
the selection, then **Move to Junk**. To get mail back, choose **All Junk →
Sync all**, select the messages and use **Organize… → Not junk — restore to Inbox…**.
Confirm **Restore to Inbox**. This works from an individual Junk or Spam folder too.

Reports require confirmation and have no Undo. Known junk stays out of
new mail alerts. Restoring it leaves alerts quiet. Each provider determines
how reports train its filter.

| Provider | Junk handling | Other folder changes |
| --- | --- | --- |
| Gmail | Applies Spam and removes Inbox. Restoring reverses this. | Archive shows mail outside Inbox, Sent, Drafts, Spam and Trash. A message can appear under several labels. Refresh each view. |
| Outlook.com and Microsoft 365 | Receives a junk or not-junk report with a move request. | Uses the account’s folders, including Deleted Items. |
| Fastmail JMAP | Updates junk keywords and folder together. | Needs permission to remove and add mail in the affected folders. |
| IMAP, including iCloud, app-password Fastmail and Proton Mail Bridge | Moves mail without a separate report. A retained junk flag may keep a restored message quiet. | Needs writable folders and server support for `MOVE` and `UIDPLUS`. |

## Undo a move or recover after an interruption

- **Undo** reverses the last confirmed archive, move, trash or restore
  while the app stays open. You can switch folders first.
- If only part of a batch succeeds, review the remaining selection.
  **Retry** works on the remaining messages. A report asks for confirmation
  again. Undo can retry reversals the server confirms did not happen.
- If the connection drops, the account changes or another app moves the
  mail, sync both folders before repeating an action. Use **Sync all**
  for a combined mailbox. Emaild never automatically repeats a move.
- If an action is missing, check for one matching destination and ask
  the owner about write access to both folders.
