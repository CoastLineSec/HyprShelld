# Work with an online drive

[User guide](../index.md) · [Files](../files.md)

For a single download, use **Save a copy**. For repeated edits offline,
[keep a WebDAV folder on this computer](#keep-a-webdav-file-or-folder-offline).

## Browse an online drive

1. Open **Settings → Apps & accounts → Online Accounts**. Connect Files and
   enable **Show in Files** for the drive. Replacing a connection can require
   fresh approval.
2. Open the destination folder on this computer. For an upload, select the
   local file first.
3. Press **Ctrl+Shift+D** or choose **Online drives**. Select the drive and
   open a folder. **Up** takes you back.
4. Choose **Save a copy** to download, **Open** to download a separate copy
   and view it, or **Upload selection** to send a file. Choose an unused
   name. Each transfer can be up to 256 MiB.

When moving or copying within the drive, include the name in the path,
such as `/Projects/Brief.pdf`. **Delete affects the original on the drive**
and may remove a folder’s entire contents. After an interruption check
both locations before repeating a change.

Turn off **Show in Files** to revoke access. Locally saved files remain.
[Check connection requirements](../accounts/files.md).

## What each drive supports

| Connection | What to expect |
|---|---|
| Nextcloud, Fastmail, mailbox.org, Synology, custom WebDAV | Browse the connected collection. The server determines available actions. Offline sync needs reliable file revisions. |
| OneDrive | Browse the connected drive. Shared shortcuts to other drives are skipped. |
| Dropbox | Downloadable items can be saved locally. Folder deletion is unavailable because the service cannot check a folder revision for this action. |
| Google Drive | Work in My Drive. IDs distinguish same-name entries. Save Docs, Sheets, Slides and Drawings as PDFs up to 10 MiB. Only individual files can be copied. **Move to Trash** places the original in Google Drive Trash. |

OneDrive, Dropbox and Google Drive require a build configured for the
corresponding sign-in service. These drives support on-demand transfers.
Files can resume some interrupted uploads during the same operation.
After a restart, check the destination before retrying.

Proton Drive and experimental iCloud Drive connection checks do not give
Files permission to browse those drives.

## Keep a WebDAV file or folder offline

1. Select **Keep offline** on a supported drive. Start with a subfolder.
   The limit defaults to 1,024 MiB per selection. Review the estimate.
2. Choose a local parent folder with an unused destination name or let
   Files manage the copy in private storage.
3. Open **Offline copies** and select **Sync now** to check both sides.
   New files and edits sync when the server provides reliable revisions.
   Run it again for edits made during an upload.

Deletions never propagate automatically. If something is missing, restore
it to its original location and sync again, or stop syncing. Hidden files,
links and overlapping selections can prevent sync. Each selection supports
1,024 entries, 128 folders and 256 MiB per file.

**Sync offline copies automatically** starts off. It checks all eligible
selections about every 15 minutes during the desktop session, even with
Files closed. Checks wait for known power status and an unmetered network.
They defer during sleep, low battery or power saving. Manual sync remains available.

## Resolve an offline conflict

Open **Offline copies**, choose the affected selection and click
**Review conflicts…**. Select a file to compare local and server sizes
and available modification times. Confirm one choice at a time.

| Choice | Synced file | Saved in **Earlier copies** |
| --- | --- | --- |
| **Keep both** | Server version | A separate pair of local and server versions |
| **Use local** | Local version uploaded to the drive | Previous server version |
| **Use server** | Server version downloaded to this computer | Previous local version |

Files rechecks both versions before applying the choice. Review again if
either changed. An uncertain upload needs a manual **Sync now**.

**Earlier copies** opens the recovery folder. For a folder you chose,
these files stay beside the working copy. **Local recovery** in the drive
list finds private copies after freeing space, forgetting a selection or
disconnecting an account.

## Stop syncing without losing your files

- **Pause** suspends updates.
- **Stop syncing** leaves both files in place. **Forget selection** then
  removes the sync record. To start over, choose an unused location.
- **Free up space** removes only a verified, unchanged managed copy.
