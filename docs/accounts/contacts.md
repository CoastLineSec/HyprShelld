# Connect an address book

[User guide](../index.md) · [Online Accounts](../online-accounts.md) · [Contactsd](../contactsd.md)

1. Open **Settings → Apps & accounts → Online Accounts**. Choose **Add Contacts
   account**, under **Contacts accounts** if you already have one. To link
   a book to an existing account, choose **Connect Contacts** on its card.
2. Name the connection. For browser access, select **Sign in**. For CardDAV,
   enter the details below and choose **Find address books**.
3. Books start unchecked. Check the names and **Can edit** or **Read only**
   labels. Select individual books and choose **Connect**. Changes to a
   writable shared book may affect other people, even if the server doesn't
   label it **Shared**.
4. In **Contactsd → Organize → Online address books**, select a book.
   Check **Download only** before choosing **Sync now**.
   [Schedule sync and control uploads](../contactsd.md#schedule-sync-and-control-uploads).

## Browser access

[Check browser sign-in availability](browser.md) first.

- **Google** syncs saved contacts and groups. Other Contacts and directories
  are excluded.
- **Microsoft** syncs personal Outlook or Microsoft 365 contact folders.
  Select each subfolder separately.
- **Fastmail** supports groups and contacts in multiple books. To change
  methods, sync pending changes first. Choose **Reconnect**, select the
  method, confirm **Replace this connection** and review the books again.
  Connecting the same book twice can show duplicates.

Google and Microsoft start with **Read only**. Choose **Read and edit** for
uploads. Sync existing changes before switching back. Use **Reconnect** to
change permission or discover more books.

## CardDAV settings

Check the host before connecting. Keep credentials out of URLs.

| Provider | What to enter |
| --- | --- |
| Fastmail | Full username and a Contacts app password. No browser registration needed. |
| Nextcloud | HTTPS base address including any installation path, username and dedicated app password. Settings adds `/remote.php/dav/`. The system address book is excluded. |
| iCloud | Apple Account email and an [app-specific password](https://support.apple.com/en-us/102654). |
| mailbox.org | Primary email and a CardDAV application password. |
| Synology | Complete HTTPS book URL from Synology Contacts, including port and book path, plus that service's credentials. |
| Custom | HTTPS server or book URL, username and a dedicated app password if available. |

## Pause or disconnect

In **Contacts accounts**, pausing keeps contacts and pending edits. Resuming
can upload them. Use **Save a local copy** to keep pending work before
deselecting a book or disconnecting. Unchanged local copies disappear on
refresh. Disconnect Contacts before removing the linked account. Remote
contacts remain.

[Choose which books can suggest Emaild recipients](../apps/email-recipients.md#use-contacts)
