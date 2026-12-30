# Sync an address book

[User guide](../index.md) · [Contactsd](../contactsd.md)

## Make the first copy

1. Choose **Settings → Apps & accounts → Online Accounts**, connect Contacts and select address books. This checks book details.
2. In Contactsd open **Organize → Online address books** and select a book. For a local view without uploads, enable **Download only** in the book’s settings.
3. Choose **Sync now** to download contacts. **All Contacts** identifies the source of each online card.

Use **Ctrl+N** inside a writable book to add a contact there. **Ctrl+F** searches the book. Move down the results and press **Enter** to open a card.

## Choose a default address book

Open **Organize → Online address books**, choose a writable book and
open **Settings**. Enable **Default for new contacts** and choose **Save**.
The main window’s **New contact** action and **Ctrl+N** now open that
book. Check the account and book name in the editor before saving.

If the default is paused, disconnected or unavailable, Contacts asks you
to choose another destination. To return to local storage, open **Online
address books** and choose **Use this device** below the list. To keep
just one card local, choose **Organize → New on this device**.

## Schedule sync and control uploads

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

## When a contact is incomplete

Online contacts can use any part of a name, a nickname, an organization,
an email address or a phone number as their label. A contact without
a usable label stays on the server and appears in the skipped count.

An **Incomplete · Read only** card shows the details Contacts could read
or the last available copy. Its edits stay on this device so a sync cannot
remove fields from the server. Other contacts continue to sync.

The book shows a count of skipped contacts and their names when available.
Check those entries in the provider's address book, then **Sync now** after
correcting them. Review any pending changes once the full card is available.

## Review pending changes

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

## Let Emaild suggest addresses

To use a book in Emaild, select it when approving the sending profile
in Contacts. Each approval covers one book. Use **Allow another address
book** in Emaild to add another. **Organize → Emaild access** lets you
revoke individual books. Revoking in Emaild removes all book approvals
for the selected sending profile.

[Check provider-specific behavior](contacts-providers.md) · [Back up local contacts](contacts-cards.md#restore-a-local-address-book)
