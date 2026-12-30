# Choose how to sync contacts by provider

[User guide](../index.md) · [Contactsd](../contactsd.md)

[Connect a book and run the first sync](contacts-sync.md) before following the steps for your provider. Check the access label before changing a shared contact.

## Fastmail groups and shared cards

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

## CardDAV books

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

Contacts displays the first readable inline JPEG or PNG. It never follows
photo links. Adding, changing or removing a picture keeps other photos
stored with the card. Removing one picture can reveal the next one.
If a new picture would take the card over 64 KiB, choose a smaller one
before saving.

If a card contains several notes, job titles or organization names, you
edit the last value of each. Clearing it can reveal an earlier one after
sync. You may need to confirm the result once if the server does not
return a version. Additional departments use the `X-DEPARTMENT` field,
which some other apps may hide.

## Google Contacts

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

## Outlook and Microsoft 365 folders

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
