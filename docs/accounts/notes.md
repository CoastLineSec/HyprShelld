# Keep notes online

[User guide](../index.md) · [Online Accounts](../online-accounts.md) · [Notepadd](../notepadd.md)

Notes starts off for each account. Scratch Pad always stays on this computer.

## Turn on Nextcloud Notes

1. [Connect Nextcloud](browser.md#add-a-nextcloud-account). The server
   needs the Nextcloud Notes app with [Notes API](https://github.com/nextcloud/notes/blob/main/docs/api/v1.md)
   1.2 or later.
2. In **Settings → Apps & accounts → Online Accounts**, select the saved
   account and choose **Turn on Notes…**.
3. Review access and confirm **Turn on Notes**. This reuses the saved app
   password and permits downloading, changing and deleting notes.
4. In **Notepadd → Notes**, choose that account.
   [Sync and work offline](../apps/notepad-nextcloud.md).

## Turn on Fastmail Notes

1. [Connect Fastmail Email](email.md) with IMAP and a Mail app password.
   Browser or calendar sign-in alone won't enable Notes.
2. Select the account in **Online Accounts**. Choose **Turn on Notes…** and
   check the incoming login. The password can access the whole mailbox.
   The Notes integration uses the Notes folder. Emaild access stays separate.
3. Confirm **Turn on Notes**. Open the account under **Notepadd → Notes**.
   Choose **View Original** for formatting and pictures.
   [Publish a separate text copy](../apps/notepad-fastmail.md) to keep
   the original intact.

## Stop access

Select **Turn off Notes…** and confirm. Removing the account or replacing
its sign-in can also end access. A request already sent may finish.
Choose what to do with the disconnected copies in Notepadd. Reconnecting
Nextcloud starts a new collection.
