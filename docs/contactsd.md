# Contactsd

[User guide](index.md) · [Appearance](appearance.md)

Open **Contactsd** from the application launcher or run `hyprshelld-contacts`.
To change its availability, open **Settings → Components → Shell Applications**.
Finish editing a contact before disabling the app. Disabling it preserves your
address book.

## Save a contact on this device

1. Choose **Organize → New on this device**, then **Person** or **Company**.
   **New contact** and **Ctrl+N** also save locally until you choose a
   different default address book.
2. Enter a name, organization, phone number or email address. For a company,
   the organization appears first. Use **Add** beside Email, Phone or Addresses
   for additional entries. Each has its own label.
3. Choose **Favorite** for quick access. Select **Save** or press **Ctrl+S**.
   Check any error before leaving the editor. An unsuccessful save keeps the
   edit open. If a change could not be confirmed, check the saved card before
   repeating it.

Search with **Ctrl+F** by name, organization, phone, address or email. Select a
card and choose **Edit** or press **Ctrl+E**. In a narrow window, open the
person to see the card and use **Escape** to return to the list. A star toggles
membership in **Favorites**.

## Recover a deleted contact

Choose **Delete** and confirm. Choose **Undo** straight away or open **Trash**,
select the card and choose **Restore**. Trash survives restarts. Deleting a
card moves it out of search in **All Contacts** and **Favorites**.

Local cards live in the user's private data directory under
`hyprshelld/contactsd`. They work offline and do not require an online account.
The application follows the desktop control style, palette and animation
preferences.

## Open a location

Under an address choose **Copy**, **View map** or **Directions**. Ordinary street
addresses can open directly with a saved provider. Review multi-line addresses
and remove private instructions before opening them. The review changes only
the destination sent to the browser. See [Maps](settings.md#maps) to change
the provider for all applications.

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

## Work with online contacts

Go to **Settings → Online Accounts** to connect Contacts and choose the
address books you want. Then open **Organize → Online address books**
in Contacts, select a book and choose **Sync now**. Connecting a book
checks its metadata. Sync downloads the people. The main All Contacts
view includes active books and identifies the source of each online card.

Use **New contact** or **Ctrl+N** inside a writable book to add someone
there. Press **Ctrl+F** to search the book, then use the down arrow and
**Enter** to open a result. Use **Escape** to go back.

Book edits and deletions are queued locally, including across restarts.
Choose **Sync now** to send changes and check the server. A sync processes up to 50 queued
changes. Check the pending count before disconnecting. A read-only book
does not allow changes. Sharing a vCard and backing up local contacts do
not change the server.

If two versions differ, review them before choosing **Use server**,
**Keep mine**, **Keep both** or **Merge**. The available choices depend
on whether either version has been deleted. A server edit may change
the effect of a pending deletion. Review the confirmation before
applying your choice. Sync again to send any remaining changes.

Pausing a book stops transfers and removes it from suggestions. If you
disconnect a book with pending work, use **Save a local copy** for each
pending card. If a book changes while you are editing, the editor keeps
your draft open. Choose **Save a local copy** to keep the visible fields
on this device without uploading the draft or copying group memberships.
Disconnecting leaves contacts on the server. Local backups exclude online
data and access permissions.

To use a book in Emaild, select it when approving the sending profile
in Contacts. Each approval covers one book. Use **Allow another address
book** in Emaild to add another. **Organize → Emaild access** lets you
revoke individual books. Revoking in Emaild removes all book approvals
for the selected sending profile.

### Choose a default address book

Open **Organize → Online address books**, choose a writable book and
open **Settings**. Enable **Default for new contacts** and choose **Save**.
The main window’s **New contact** action and **Ctrl+N** now open that
book. Check the account and book name in the editor before saving.

If the default is paused, disconnected or unavailable, Contacts asks you
to choose another destination. To return to local storage, open **Online
address books** and choose **Use this device** below the list. To keep
just one card local, choose **Organize → New on this device**.

### Schedule sync and control uploads

Each book starts on **Manual**. Open a book’s **Settings**, choose **Sync
frequency** and select **Save**. Available intervals range from 15 minutes
to one day. Choose **Sync now** for the first successful sync. After that,
the schedule can run with the Contacts window closed. Select **Manual**
again to turn the schedule off.

- **Download only** disables editing and uploads in a writable book.
  Pending edits and deletions stay on the device. Turning this option off
  allows them to upload on the next manual or scheduled sync. A download-only
  book cannot be the default for new contacts.
- Background sync normally waits for an unmetered network and external
  power. You can allow metered or unknown network status and battery or
  unknown power status independently. Sleep, low battery, power saver and
  offline status still postpone background sync.
- Check the book for errors, pending moves, interrupted uploads or
  conflicts if scheduled updates stop. Resolve any conflict and use
  **Sync now** to check the result. Manual sync bypasses scheduling and
  power restrictions while respecting **Download only**.

### Fastmail groups and shared cards

With Fastmail browser sign-in, select a book and choose **Sync now** to
load contacts and groups. Use the group selector to narrow the list. In
a writable book, **New group** creates a group on Fastmail immediately.
When editing a person, use **Groups and books** to change membership.
Save the card and sync to send those changes.

A person in multiple Fastmail books appears once in All Contacts. Editing
a shared person's name or contact methods changes that record in the other
books too. Each book has its own groups. A deletion removes the card from
the current book. If it is the last book, the server deletes the card.
Only selected books are offered for editing. Server photos are preserved
when you edit other fields. The browser connection does not download or
edit those photos.

Finish syncing any pending edits before switching between browser and
app-password access. After an interrupted browser authorization, reconnect
in Online Accounts if asked. Recheck the selected books and Emaild
permissions after replacing a connection.

### CardDAV books

For Nextcloud, iCloud, mailbox.org, Synology, Fastmail with an app
password or a custom server, choose each book in Online Accounts.
Changes to a shared book can reach other people. Check the access label
before editing. A Nextcloud system directory is excluded. For Synology,
connect each exact book URL separately.

A first sync checks the full list of resources and their versions.
When the server supports [WebDAV collection sync](https://www.rfc-editor.org/rfc/rfc6578),
Contacts saves a sync token to request changes on subsequent refreshes.
If the server does not support this feature or the token expires, Contacts
compares the full list again. A book can have up to 5,000 resources. Each XML
response is limited to 12 MiB and the complete processed result to
15 MiB. If verification fails, the previous local copy stays available.
A server may also set a smaller limit on individual cards. Reduce the
photo or fields and sync again if it rejects a large card.

CardDAV group records stay on the server. They do not appear as people
or editable groups here. Existing provider extensions stay with their
source when you edit a supported card.

### Google Contacts

The Google book contains saved contacts. Email suggestions learned from
mail, Google's Other Contacts and your organization's directory stay
separate. Choose read-only access if you just want to look up people.
Changing this access requires a new authorization in Online Accounts.

After syncing, filter by a personal group or use **New group** to create
one immediately. When editing a card, choose **Groups…**, adjust the
memberships, save and sync. System groups are managed by Google. Changes
to other fields leave photos at the provider.

Each sync requests changes since your last completed update. When the
provider expires that history, Contacts downloads a fresh list and compares
it with pending changes. Your offline edits stay available for review.
Google may take time to show a new change in its sync feed. After an
interrupted save, sync before adding the contact again. For deletion,
Contacts checks the server version just before you delete. An edit made
between that check and the deletion can still be lost.

### Outlook and Microsoft 365 folders

In Online Accounts, choose the Microsoft contact folders to sync.
Each selected folder, including a nested folder, has its own saved
position in the change history. A reset in one folder refreshes that
folder. An Outlook move can appear after syncing the source and destination.
If the original has unsent changes, review the conflict before making
a new copy.

To move a saved contact between two selected, writable folders in one
Microsoft account, follow these steps.

1. Sync the original. Choose **Move to folder…**, select a destination
   and confirm the copy.
2. Sync the destination and review the saved copy. **Only supported
   visible fields are copied.** Photos, extensions or other information
   held by Outlook may be missing. Keep the original if you need them.
3. Return to the original and choose **Finish move…**. Confirm removal,
   then sync its folder. Contacts checks the destination again before
   requesting deletion. If access or the copies change, review them first.

These are separate server operations. **Cancel move…** keeps the original
and any uploaded copy. It discards an unchanged, unsent copy. If a request
was interrupted, sync again before retrying. Check Outlook for a possible
existing copy before choosing to create another.
