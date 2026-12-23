# Organize and share contact cards

[User guide](../index.md) · [Contactsd](../contactsd.md)

## Personalize a card

In **Edit**, use **Add field** for nicknames, previous and phonetic names,
pronouns, birthdays, anniversaries, relationships, roles, websites, messaging,
social profiles and custom values. For dates, use `YYYY-MM-DD` or `--MM-DD`
when you only know the month and day. Use the arrows beside an email, phone or
address to put the preferred entry first.

Choose **Add photo** for a local JPEG or PNG. Adjust the crop, zoom and position,
then choose **Use photo** and save the card. The card keeps a small square
copy. Removing the picture leaves the original file alone.

Use **Private note** for a separate device-only note. Choose **Show private
note** on an individual card to read it. Hiding the note is a display choice.
Anyone who can edit the card on this device can read it.

## Open a location

Under an address choose **Copy**, **View map** or **Directions**. Ordinary street
addresses can open directly with a saved provider. Review multi-line addresses
and remove private instructions before opening them. The review changes only
the destination sent to the browser. See [Maps](../settings.md#maps) to change
the provider for all applications.

## Organize contacts

- Select your own card and choose **Organize → Make My Card**. Find it again
  under **My Card**. This designation does not change email sending identities.
- In the editor, add a name under **Lists**. Give other contacts the same list
  name to group them. Open **Organize** to view the list.
- Enter a search, choose **Organize**, name the smart list and save. Smart lists
  repeat that search across active contacts. Removing a smart list keeps the
  contacts.
- Choose **Organize → Link another card**, select the second person and review
  the names and addresses. Confirm only if they belong together. All Contacts
  shows one combined entry. Search and individual filters still show matches
  from each original. Select the specific source above the card to edit or
  delete only that record. To separate a source, select another card in the
  group and choose **Organize → Unlink**. Up to seven records can be linked.

## Import, share and back up contacts

Choose **Files → Import vCards** and review the cards. Contacts accepts local
vCard 3.0 and 4.0 files up to 8 MiB with at most 500 cards of 64 KiB each.
Remote pictures are never fetched. Check warnings about omitted fields.
Possible duplicates are skipped by default. Clear **Skip possible duplicates**
to keep separate cards. Import adds the reviewed cards in one step. If your
address book changes during review, open the file again.

To send someone a copy, select an individual card and choose **Organize →
Share a vCard**. Review the checked fields, select a version and save a
`.vcf` file. Private notes and internal identifiers are always excluded.
Saving a file does not send it to anyone.

## Restore a local address book

**Files → Back up** saves the local address book, including private notes,
photos, links, lists, My Card and Trash. Keep the JSON file in a private
folder. It is readable without a password. Backups are limited to 16 MiB.
**Files → Restore** checks the backup and shows the card count before asking
you to confirm. Restoring replaces the entire local collection and cannot be
undone. Make a fresh backup before restoring an earlier one.

## Use a card with Emaild

**Write email** opens your desktop mail handler with one address. Emaild lets
you review the sending account and draft before sending. To attach a card
instead, use **Organize → Share a vCard**, review the fields and choose
**Email**. Confirm the new draft in Emaild. Existing drafts stay separate.

Emaild requests permission separately for each sending profile. **Allow**
enables suggestions from up to 1,000 local mailboxes. Only names and
addresses from the approved source are shared. A one-time selection shares
just the chosen address. Choose **Organize → Emaild access** to review
profiles or revoke access. Restoring a backup clears approvals. Recent
recipients and existing drafts are managed separately in Emaild.

For a shared online book, [check which profiles can suggest contacts](contacts-sync.md#let-emaild-suggest-addresses).
