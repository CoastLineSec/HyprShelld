# Address a message

[User guide](../index.md) · [Emaild](../emaild.md)

## Add and review recipients

Type an address in **To**, **Cc** or **Bcc**. Press **Enter**, type a comma
or semicolon, or move to another field to turn a complete address into a
recipient chip. You can paste a list separated by commas, semicolons, tabs
or line breaks. Put names containing commas in quotes, as in
`"Ellis, Mara" <mara@example.test>`.

Choose **Review** to visit a possible mistake or duplicate. Emaild checks
common address formats locally. It compares the full address across all
three fields, ignoring capitalization and display names. It keeps both
entries so you can decide which one belongs in the draft. An address
with a different +tag counts separately. Review can reveal a hidden
**Cc** or **Bcc** field.

Select a chip to edit the full name and address. Press **Enter** to apply
the edit or **Escape** to undo it. Use **×** on a chip to remove it.
When the row fills up, use the arrows to reach the other recipients.

| With keyboard focus | Keys | Action |
| --- | --- | --- |
| Start of the text entry | **Left** or **Backspace** | Focus the last chip |
| Chip | **Left** / **Right** | Move between recipients |
| Chip | **Home** / **End** | Go to the first chip or the text entry |
| Chip | **Enter** or **F2** | Edit the recipient |
| Chip | **Delete** or **Backspace** | Remove the recipient |

Unfinished addresses and warnings do not prevent autosave. Reopening a
draft restores the last saved text, including an edit in progress. Each
field holds up to 4,096 characters. If an edit exceeds the limit or includes
unsupported control characters, Emaild keeps the previous entry and shows
a warning. Split a long list or shorten it before trying again.

## Use recent recipients

Type part of a name or email address in **To**, **Cc** or **Bcc**. The list
shows up to five matches for the draft’s account. Matches at the start of a
name or address come first, with the most recent in each group shown first.
Addresses already in any of the three fields are filtered out, including
those in hidden copy fields.

- Click a suggestion or use **↑** and **↓** to highlight one, then press
  **Enter** or **Tab** to insert it.
- Press **Escape** to dismiss the list and keep typing. Moving focus away
  never accepts a highlighted suggestion.

Emaild remembers up to 200 addresses per account on this device. History
starts empty and grows when Emaild confirms the sent copy of a message.
It learns only from **To** and **Cc**. Choosing a suggestion in **Bcc**
does not add it to history or make it more recent. Emaild leaves received
mail, old Sent folders, unsent drafts and online contacts out of this list.

Open **Preferences → General → Recipient suggestions** and choose the
account. Changes take effect immediately.

- Filter by name or address and choose **Remove** to forget one entry.
  You can also move down from the filter and press **Delete** on an entry.
- Choose **Clear history** and confirm to remove all saved suggestions for
  that account. Your messages stay in place. A later send can add an address
  again.
- **Remember recent recipients** starts on. Turning it off stops
  collection and hides existing entries. Clear the history to delete them
  as well. Turning it back on resumes collection for future messages.

## Use Contacts

Under **Preferences → General → Recipient suggestions**, choose the sending profile
and select **Use Contacts**. Review the permission in Contacts. Use **Revoke
access** to remove these suggestions. Recent recipients have a separate
control. Names and addresses are matched in the composer, including when you
type in Bcc. Contacts does not receive the typed text or other recipients.

Use the address picker beside a recipient field to choose one address without
granting continuing access. If Contacts is unavailable, enter an address as
usual. Changing profiles clears Contacts suggestions for the previous profile.

For a received message, choose **Contacts** to review the sender or
a visible To or Cc address. Check the actual address before creating or
updating a card. A name match does not verify a sender. On a downloaded vCard,
select **Review in Contacts** and check the cards and possible duplicates
before importing.
