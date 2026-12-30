# Choose an address for replies

[User guide](../index.md) · [Emaild](../emaild.md)

## Choose a From address

1. Choose **Sync inbox** to refresh verified senders. Repeat after changing
   aliases. Emaild checks up to 100 entries per account and skips wildcards.
   A lookup can fail even while incoming mail works.
2. Open **Preferences → General → Default From address**. For Gmail or Fastmail JMAP,
   select a sender and choose **Save**. This changes only this computer.
3. To override the default once, pick another available address in the editor.

| Account | Sender |
| --- | --- |
| Gmail | Primary or accepted send-as aliases. **Automatic** follows Gmail’s default, falling back to the primary address. |
| Fastmail JMAP | Authorized addresses. **Automatic** prefers your login, then the first address alphabetically. |
| Microsoft | Verified primary mailbox only. |
| IMAP/SMTP and Proton Mail Bridge | [Authenticated outgoing address](email-providers.md#send-with-smtp) only. |

New drafts and forwards use your default. For replies, Emaild checks
**To**, then **Cc** if no address matched. A message to your shop alias
copying your personal address starts a reply from the shop. Several matches
at the same level use your default. From Sent, Emaild checks the original sender.

## Set a signature for each address

In **Preferences → Signatures**, select an account and a verified **From**
address. Enter up to 4,096 plain-text characters and check the preview.

- **New messages** starts on. Enable **Replies & forwards** separately
  and choose where the signature goes relative to quoted text. Turn both
  off for manual insertion.
- Choose **Save**, or **Clear → Save** to remove a saved signature.
- **Insert signature** and **Remove signature** beside From affect one
  message. Switching senders updates automatic signatures. Edits and
  removals stay in place.

Saved drafts, duplicates and exports can include your old signature.
Check for personal details before sharing an [export](email-export.md).

## Reply or forward a message

Open a message in an account or combined mailbox. Choose an action above
the subject or use its shortcut.

| Action | Shortcut | Initial recipients |
| --- | --- | --- |
| **Reply** | **Ctrl+R** | The Reply-To address when present, otherwise the sender. For sent mail, the first available original recipient. |
| **Reply All** | **Ctrl+Shift+R** | The reply recipients and the original visible To and Cc recipients. |
| **Forward** | **Ctrl+Shift+F** | You enter the new recipients. |

1. Check the account and **From** address. Emaild selects the account
   that received the message, even in All Inboxes. You can choose another
   enabled account and one of its [available addresses](#choose-a-from-address).
   That account owns the draft and its saved files.
2. For a forward, check any files to include. All start unchecked. Emaild
   reuses downloaded files and fetches only missing selections. **Stop
   download** cancels preparation. If a download fails, try again or clear
   that file. Emaild waits for all selected files before creating the draft.
3. Choose **Create draft**. Write above the plain-text quote and review the
   recipients. Emaild removes duplicates and skips recognized addresses of
   all active accounts, including their verified aliases. Review the list
   for addresses your provider did not identify.
   If no usable reply address is available, fill in **To** yourself.
   **Bcc** starts empty. A forward can still quote the original visible
   To and Cc addresses, so review the quoted text before sharing it.

An unusually long subject or recipient list can be shortened or omitted
while the rest of the mailbox keeps syncing. If a reply address could not
be read in full, **Reply** leaves **To** empty. **Reply All** warns you
about an incomplete list instead of creating a draft with missing recipients.
Use **Reply** to enter them yourself. **Forward** is still available.

The editor opens after the first local save. If Emaild closes unexpectedly,
reopen the draft under the chosen account's **Local drafts**. Forwarded
files are independent copies. Replies preserve available conversation IDs.
Creating, editing and exporting these drafts never sends mail.

After an upgrade, an older cached message may lack separate recipient
fields. Sync its folder and reopen the message. Use **Load older** if
needed to refresh an earlier page. For Microsoft accounts, refresh the
folder once before loading older pages.
