# Show a drive in Files

[User guide](../index.md) · [Online Accounts](../online-accounts.md) · [Files](../files.md)

1. In **Settings → Apps & accounts → Online Accounts**, select the saved
   account. For Google Drive or OneDrive choose **Connect Files** and
   [approve access](browser.md#authorize-a-provider-service). For
   [Dropbox](browser.md#connect-dropbox-files), add a Files account.
   For WebDAV, use the steps below.
2. Wait for the connection check. Turn on **Show in Files** for this
   drive. If unavailable, check **Apps & accounts → Components →
   Shell Applications → Files**.
3. In Files, press **Ctrl+Shift+D** and select the drive.
   [Browse the drive or keep a WebDAV folder offline](../apps/files-drives.md).

Showing a drive enables changes within the server's permissions. Offline
sync is a separate choice. A missing OneDrive may show **No drive available**.
Try **Check files** again once Microsoft has provisioned it.

## Connect Files over WebDAV

- **Nextcloud** — [connect the account](browser.md#add-a-nextcloud-account),
  then choose **Connect files**. Settings uses the saved authorization and
  derives your Files collection.
- **Fastmail or mailbox.org** — choose **Add account → provider → Files**.
  Check the preset server and use the appropriate app password.
- **Synology or custom server** — choose **Files** and use the exact HTTPS
  collection address, login and password. Synology needs its WebDAV Server
  package and a direct or VPN address. QuickConnect isn't a collection URL.

The check reads metadata for the collection root. To access folders, enable
**Show in Files** and open the drive.

## Stop access

Save pending local work. Turn off **Show in Files** to withdraw access.
Downloaded copies remain. **Disconnect** removes the service connection.
Replacements need a new approval.

[Proton Drive CLI](proton.md#link-proton-drive-cli) and
[experimental iCloud Drive](icloud.md) allow validation only.
They have no **Show in Files** switch.
