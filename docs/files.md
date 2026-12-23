# Files

[User guide](index.md) · [Components](components.md) · [Appearance](appearance.md#choose-a-control-style)

Open **Files** from the launcher or run `hyprshelld-files` in your HyprShelld
session. By default it starts in **Home** with a single pane. Launching it again brings the same window
forward. If the app is unavailable, check **Settings → Components → Shell
Applications → Files**. Finish or cancel any open edits and active transfers
before turning it off.

## Choose how Files opens

Choose **More actions → Files settings…** or press **Ctrl+,**. You can also
open **Settings → Components → Shell Applications → Files settings…**.
Changes apply to open windows. Startup choices apply the next time you
launch Files.

- **Home** opens your home folder. **Choose a folder…** lets you select
  another local folder. If that folder is unavailable, Files opens Home.
- **Previous local tabs** saves the last window's local folders, active tab
  and split panes on close. Restoring skips hidden locations, symbolic
  links, network shares, extra mounts and unavailable folders. Opening
  an explicit path takes priority. Switching away clears the saved tabs.
- Turn on **Open in Split View** to start new tabs with two panes. Choose
  **Automatic**, **Side by side** or **Top and bottom**. Files adjusts the
  layout when the window is too narrow or short.
- Turn on **Open with a single click** to open entries directly. Use
  **Ctrl+click** for selection without opening.

**Reset…** restores the common defaults and clears the saved tabs. It keeps
individual folder settings and pinned shares.

## Protect documents in Secret Folder

Secret Folder is off by default. Go to **Files settings → Privacy · Secret
Folder**, turn on **Enable Secret Folder** and choose **Set up or open
Secret Folder…**. You need local storage, UDisks2 and ext4 support.

1. Use the default password protection, or select **Require this TPM 2.0
   as well as a password** if available. This binds normal unlock to this
   machine. A TPM reset or replacement requires your recovery key.
2. Select **Next**. Write down the recovery key offline and keep it separate
   from your computer and backups. Anyone with this key can unlock the folder.
3. Enter the full key again, including dashes. Set and confirm a separate
   password of at least 12 characters. Choose **Create**, then **Unlock**.
   Test recovery with a disposable document before relying on the folder.

Open the folder again through **More actions → Unlock Secret Folder…**.
The sidebar shortcut appears while unlocked. To keep it visible while
locked, turn on **Show shortcut when locked**. Hiding it leaves the
container’s existence and size visible to other tools.

### How storage grows

Creating Secret Folder reserves 512 MiB. Files automatically adds space
when an import needs it, including in folders created with an earlier
version. There is no capacity to select. Files reuses space freed by
deletions inside the folder. Deleting a document does not shrink the
encrypted filesystem.

While unlocked, the container is a sparse file. Other tools may show a
large **apparent size**. Check **size on disk** for actual usage.
Growth requires a local filesystem that supports sparse files and space
reservation. Files reserves space before expanding ext4 and keeps a
margin of free space on the host drive. If growth fails, the original
stays in place. Check free space and storage permissions, then retry.

Automatic growth runs during **Import…**. External editors writing
directly to the open folder can only use the space already available
inside it.

### Work with private documents

- **Import…** copies a local file. The original stays in place. The folder
  accepts up to 4,096 individual files in one list. Directories, symbolic
  links and hard-linked files are excluded.
- **Open…** asks before handing supported documents to an external app.
  While unlocked, other programs running as you can access files and may
  keep their own history, temporary files or copies.
- **Export…** asks before saving an **unencrypted** copy. Choose a new
  filename. Copies and backups need a local filesystem that supports
  private temporary files.
- **Delete…** requires confirmation and permanently removes a document.
  Files keeps this location out of regular Trash, search, recent items,
  saved tabs, previews, transfers and drive sync.

Choose **Lock** when you finish. Closing the dialog alone leaves the
folder unlocked. Files requests a lock after 10 minutes of inactivity in
Files, when the last window closes, when the desktop locks and on sleep
or session shutdown. Change the timer to 1–120 minutes in Files settings.
**Lock pending** means the storage may still be accessible. Save and close
external documents. Files retries while running and makes a bounded
cleanup attempt on service exit. Confirm the lock before leaving a shared
machine.

### Back up and recover Secret Folder

While locked, save an encrypted backup under a new name. Keep the recovery
key separately. **Restore encrypted backup…** is available during setup
when no folder exists. Choose a trusted backup and enter its recovery key.
A backup retains the credentials it had when created, even after you
change the current password. On different hardware use the recovery key
to unlock a TPM-bound backup.

Use **Use recovery key** instead of your password to unlock or change a
forgotten password. Changing a TPM-bound password requires the original
TPM. If you lose both ways to unlock the folder, Files cannot recover it.

Turning off Secret Folder requests a lock and preserves the container.
**Remove folder…** requires unlocking credentials and typing `DELETE`.
This permanently deletes the container. Keep a verified backup first.

## Find a folder

Choose a location in **Places**. Only existing standard folders are listed.
Choose **File System** to start at `/`. In a narrow window, the sidebar
button opens Places.

Double-click a folder or select it and press **Enter**. Click a name in the
path to return to that folder. Click the current folder name or press
**Ctrl+L** to type a path, such as `~/Documents`. Relative paths start in
the current folder. Press **Escape** to leave the path unchanged.

| Action | Shortcut |
| --- | --- |
| Back or forward | **Alt+Left** or **Alt+Right** |
| Parent folder | **Alt+Up** or **Backspace** |
| Home | **Alt+Home** |
| List or grid | **Ctrl+1** or **Ctrl+2** |
| Show or hide names starting with a dot | **Ctrl+H** |
| Refresh | **F5** or **Ctrl+R** |
| New folder | **Ctrl+Shift+N** |
| Rename the selection | **F2** |

Use **List** for details or **Grid** for larger icons. In the list, select
**Name**, **Modified** or **Size** to sort. Select the same heading again to
reverse the order. **Folders first** is on by default. The hidden file
choice lasts for the session.

### Customize the view

Choose **More actions → View options…** or click the zoom percentage in
the status bar. Choose the layout, sorting and visible columns. Name always
appears. Widen the pane to fit **Type**, **Owner**, **Permissions** (octal),
**Modified** and **Size**. Press **Ctrl++** or **Ctrl+-** to zoom between
75% and 200%. **Ctrl+0** returns to 100%.

Changes update the common view by default. In Files settings, turn on
**Remember individual folder views** to save changes for up to 256 local
folders. Each folder inherits options you have not changed. Select **Reset
this folder** in View options to return to the defaults. Hidden paths,
links and mounted shares use a temporary view until you leave that folder.

Switch off remembering to pause the overrides, or choose **Clear saved
folder views** to remove them. These controls leave the files untouched.

## Create a folder or rename an item

1. Choose **New folder**, or select a file or folder and choose **Rename**.
2. Enter a single name. When renaming a document, Files selects the part
   before the final extension so you can leave the extension in place.
3. Press **Enter**. If the name is already taken, change it and try again.
   Files leaves the existing item in place. A name beginning with a dot
   turns on hidden files so you can see the result.

If the folder or selected item changed while the dialog was open, cancel,
refresh and check the selection. If you lose access to a folder, choose
another location in Places. Refresh to retry after access returns.

## Select and organize items

Hold **Ctrl** while clicking to add or remove individual items. Use **Shift**
to select a range or **Ctrl+A** to select everything in the view.

| Action | Shortcut |
| --- | --- |
| Copy or cut selected items | **Ctrl+C** or **Ctrl+X** |
| Paste into the current folder | **Ctrl+V** |
| Duplicate in place | **Ctrl+D** |
| Copy absolute paths as text | **Ctrl+Shift+C** |
| Review transfers | **Ctrl+J** |

To move items, cut them in Files, open the destination and paste. You can
also right-click a folder and choose **Paste into folder**. A cut from
another application is treated as a copy.

Drag items onto a folder or into empty space. Check the destination before
choosing **Copy**, **Move** or **Link**. Drops from other apps offer only
**Copy** and **Link**. A symbolic link points to the original path. Moving
the original can break the link. Use **Make symbolic link** beside the
original, or copy items and use **Paste as link** at the destination.

To rename a group, select the items and press **F2**. Enter a name and
starting number. Review the preview before choosing **Rename**. For example,
two text files become `Notes 01.txt` and `Notes 02.txt`. Files keeps the last
extension of each filename.

## Copy a path or open a terminal

Right-click an item and choose **Copy Path**. For several items, **Copy
Paths** puts one absolute path per line on the clipboard. With nothing
selected, **Ctrl+Shift+C** copies the current folder's path.

Choose **Open in Terminal** on a folder to start there. On a file or empty
space it opens the containing folder. Files uses the desktop terminal
selected through `xdg-terminal-exec` when installed. Otherwise it uses
`TERMINAL` as an executable name or absolute path without arguments. If
that variable is empty, Files looks for Ghostty, then Kitty.

## Review transfers and resolve conflicts

Press **Ctrl+J** to check progress. An accepted transfer can continue after
you close Files. Reopen Files to answer a question or check the result.
**Cancel** stops remaining work. Items already transferred stay in place.

When a name is taken, compare the incoming and existing items. Choose
**Keep both** for a distinct name or **Skip** to leave the existing item
alone. For eligible regular files, **Replace…** asks for confirmation.
Replacement cannot be undone. **Apply to remaining conflicts** applies
only to this transfer. **Keep both** skips names reserved for other items
in the same batch. Files never merges conflicting folders.

If a transfer was interrupted, check the original and destination before
choosing **Retry**. Use **Ctrl+H** to check any hidden
`.hyprshelld-transfer-…` folder mentioned in the message for recovery data.
Files may leave the original in place if it cannot verify a move.

When you copy, duplicate or move a folder across filesystems, Files
preserves hard links between regular files inside that folder, including
its subfolders. Editing one linked name changes the others in the new copy.
The copy is independent of the source. Names in separately selected items
are handled independently.

If the destination cannot create the links, Files warns you in **Transfers**
and saves independent copies. For a cross-filesystem move it also keeps the
original folder. Review the copies before removing anything.

Files keeps transfer records, including paths, in your private state
directory, normally `~/.local/state/hyprshelld/files/transfers`. It retains
up to 12 recent completed or cancelled records. Choose **Dismiss** to remove
a finished record without affecting your files.

## Share a file with Email

Open a draft in [Email](emaild.md#save-attachments-to-a-folder) and drag
the local files into the draft. For a file on an online drive, save a
local copy first. Review the attachments in Email before sending.

After saving attachments from Email, choose **Show in Folder**. When Files
is running and handles the desktop reveal request, it selects the saved
copies in their destination folder.

## Open a document

Double-click a document or press **Enter** to use its associated application.
For a one-time choice, select **Open with…** in the bottom bar or right-click
the item. Choose a compatible installed application. Your desktop's defaults
stay unchanged. Files does not run desktop launchers or start programs from
the file list. Executable text scripts open as text.

Files follows **Simple**, **Fluid**, **Structured** and **Precise** in
**Settings → Appearance → Control style**. It uses local folders and the
paths already available on your system. Connecting a drive in
[Online Accounts](online-accounts.md) does not add a location or start a sync.

## Recover files or remove them permanently

Select items and press **Delete** to put them in **Trash**. If Trash is
unavailable on a volume, Files leaves the original in place.

Choose **Trash** in the sidebar. Tick the items to recover or use
**Ctrl+click** to toggle individual items, **Shift+click** for a range
or **Ctrl+A** for all. With the list focused, use **Ctrl+Up** or **Ctrl+Down** to move
without changing the selection and **Space** to toggle a row.

- **Restore** or **Enter** returns the selection to its original folders.
- **Restore to…** lets you browse for another folder or type its absolute
  path. This works even if the original folder is gone. Choose an existing
  folder on the same volume as the trashed items, using a path without
  symbolic links. To recover to another
  drive, restore on the original volume first and then move the files.
- **Keep both for duplicate names** adds numbers to conflicting names.
  Files checks the selection before restoring and never overwrites an
  existing item. If a restore stops partway through, review the destination
  and the remaining items in Trash before trying again.

**Ctrl+Z** undoes the last eligible operation in this session. It can restore
trashed items, move a renamed or moved item back, or send newly created
folders, copies and links to Trash. Undo checks the result before changing
it. Replacement, partial transfers, large batches and moves from several
original folders may have no undo record.

**Shift+Delete** asks before permanently deleting a selection. Inside Trash,
**Delete…** permanently removes the selected entry. **Empty Trash…** removes
the entries you reviewed. If another Files window changes the list while
you are confirming, cancel and review the updated list before trying again.
Permanent deletion cannot be undone.

## Check ownership and permissions

Press **Alt+Enter** on an item, or with nothing selected for the current
folder. **Properties** shows the location, type, modification date, owner,
group and permissions. On items you own, choose an available group or
change read, write and execute access, then choose **Apply**. Execute access
on a folder lets people enter it. Changes apply to that item alone.

The desktop session's existing privileges determine which changes are
available. Owner changes require administrative privileges. Files does not
elevate privileges or edit permissions through symbolic links.

## Work in more than one folder

Use **Ctrl+T** for a new tab and **Ctrl+N** for a new window. Right-click
a folder to open that location in either. **Ctrl+Tab** and **Ctrl+Shift+Tab**
switch tabs. **Ctrl+W** closes the current tab or the last tab's window.
A window holds up to 48 tabs. When another application requests a different
folder and the window is full, Files tries to open a new window.

Press **Ctrl+Shift+T** or choose **Reopen closed tab** to bring back a
recently closed local tab. Files keeps up to 16 eligible tabs in memory
for that window.

Choose **Open Split View** in More actions or press **F3**. Drag the divider
to adjust the panes. Each pane keeps its own history, selection and filter.
Click a pane or press **Ctrl+F3** to activate it. The accent line marks the
active pane. Press **F3** again to close the second pane.

Select items in the active pane. Check the destination folder in the
right-click menu, then choose **Copy to** (**Shift+F5**) or **Move to**
(**Shift+F6**). Both commands use the transfer queue and its usual conflict
handling. They require two available, distinct folders.

Files is available as a handler for local directories. To choose it for
folders, select **Files** for directories in your desktop's default application
chooser. You can also run `hyprshelld-files ~/Documents` to open one folder.
While running as the default directory handler, Files accepts **Show in
Folder** requests over FileManager1 if another file manager does not already
own that service.

## Preview a document, image or video

Press **Space** to preview the selection. Use the arrow keys to step through
items. The preview can show bounded text, images, PDF pages and video frames.
Image and video previews use FFmpeg. If a decoder is unavailable or a file
cannot be previewed safely, Files keeps its icon.

Choose **Columns** (**Ctrl+3**) to see adjacent folders or **Gallery**
(**Ctrl+4**) to browse visually. **Ctrl+I** toggles the inspector. Extra
columns and the inspector need room beside the listing. Widen the pane or
use Space in a small window. Return to List or Grid with **Ctrl+1** or
**Ctrl+2**.

Choose **Hide thumbnails** in More actions to turn off automatic previews.
In Files settings, choose **Local files only** or **Never**. You can turn
images and video frames on or off independently and lower their size limits
from 96 MiB for images and 65,536 MiB for videos. **Space** still requests a
quick preview within the built-in limits. Media decoding excludes hidden
paths, symbolic links and unsupported filesystems, including remote shares.

## Find files and save locations

Press **/** to filter the loaded names in the current pane. Type part of a
name, then press **Enter** to return to the matching items. **Escape** clears
the filter. Files clears it when you open a different folder or when it
would hide an item you just created or renamed.

In Files settings, **Filtering and search** controls the default type and
date for recursive searches. Press **Ctrl+F** to search the current folder and its subfolders. Enter a
name, choose **Type** or **Modified**, or combine all three. For example,
leave the name blank and select **Images** and **Last 7 days**. Under
**Custom dates**, enter a start date, an end date or both as YYYY-MM-DD.
The results include both boundary dates in local time.

The search skips hidden items and symbolic links. It stops at 500 matches
or 100,000 examined entries. Choose a result to reveal it in its folder.
**Save search** keeps the location, name and filters. Relative dates move
with the day you run the search. Custom dates stay fixed.

**Indexed files** and **Indexed folders** use Searchd's existing index and
access settings. A local search does not enroll a folder in the index.

Use **Add to Favorites** or **Add tag** to keep a shortcut. Choose **Favorites**
or **Tags** in the sidebar to filter your collection. **Remove** forgets the
shortcut and leaves the original in place. These references use local paths.

In **Recent**, choose **Remember recent files** to keep up to 64 successfully
opened documents in your home directory. Hidden paths are excluded.
Remembering is off initially. Stop remembering to pause collection, or
choose **Clear recent** to remove old entries. These preferences and saved
paths stay in your private Files library. Each pane runs its own search.
Favorites, tags, saved searches and the history preference are shared.
If another session changes the library while you work, review its changes
and try again. Files preserves an unreadable library and still lets you
search folders.

## Create or extract a ZIP

Select files or folders and choose **Create ZIP…** or press **Ctrl+Shift+Z**.
If Files detects that a selected folder changed, review its contents,
select it again and retry.
Right-click a ZIP and choose **Browse and extract…** to review its contents
before extracting into a new folder. Choose an unused name for the output.

Files supports unencrypted stored and deflated ZIP entries. It rejects
unsafe paths, links, special files and duplicate destinations. Limits are
4,096 entries, 32 levels, 128 MiB of input for creation, 160 MiB per ZIP
and 512 MiB when extracted.

## Connect to a share or removable drive

Choose **Network** in the sidebar to discover nearby SMB servers by name.
Select a server to see its advertised shares. Select the share you want and
choose **Connect**. If a server does not advertise, enter its host name,
address or a location such as `smb://storage/photos`. The system needs
GVfs and its SMB backend for browsing. A mounted share must provide a
local path through the desktop's mount service.

Select a share, or type its full SMB address, then choose **Pin to sidebar**
and give it a name. A shortcut stores only its name and share address.
Click it to connect. If the server is offline, choose **Retry** when it is
available. Files never opens a connection just to display a shortcut.

Use **…** beside the shortcut to rename or remove it. You can also manage
shortcuts in **Files settings → Pinned shares**. Removing one leaves the
connection and saved sign-in alone. Unmounting the share or forgetting its
password keeps the shortcut.

Choose **Devices** to see volumes and mounts. Select a volume to mount,
unlock or open it. Finish active transfers before choosing **Unmount** or
**Eject**. Available actions depend on the device and installed services.
If the device is busy, close files using it and try again.

### Remember a network sign-in

Check the SMB server and share in the prompt before entering credentials.
If a server asks for an account just to show its shares, that sign-in is
separate from the sign-in for a particular share.

| Choice | What happens after a successful sign-in |
|---|---|
| **Never remember** | The default. Files leaves the keyring unchanged. |
| **Remember until logout** | Files uses the session collection of your desktop keyring. The keyring may clear it earlier if it restarts. |
| **Remember permanently** | Files uses the default persistent collection until you update or forget the entry. |

The next time this location asks for credentials, select a saved account
and choose **Connect**, or choose **Enter a password**. Discovery alone
does not submit a password. Different host names, ports and shares have
separate entries. Saving again with the same location, username, domain
and lifetime updates that entry. Changing the lifetime leaves the other
entry in place. **Never remember** leaves any previous entries intact.

Guest access and device unlock prompts do not offer these choices. If
the keyring is locked or unavailable, enter your password for this
connection. Files will report a failed save and will not switch a
session choice to permanent storage. If the share was already mounted,
reopening it may not require another sign-in.

Open **Saved share logins** under **Pinned shares** in Files settings or
from **Network**. Both links open the same
[sign-in manager](settings.md#manage-saved-network-credentials) under
**Privacy & security**. You can update or forget a saved login without
removing a pinned share. Wi-Fi profiles have their own **Saved Wi-Fi
networks** list.

## Browse an online drive

1. In **Settings → Online Accounts**, connect Files for a supported account
   and turn on **Show in Files** for that drive. This is a separate choice
   for every connection. Replacing a connection can require fresh approval.
2. Open the local folder where you want to save a copy. For an upload,
   select a local file first.
3. Choose **Online drives** or press **Ctrl+Shift+D**. Choose a drive and
   then open a folder. **Up** returns to the previous folder or drive list.
4. **Save a copy** downloads a file into the current local folder.
   **Open** saves a separate copy before opening it. **Upload selection**
   sends the selected local file to the displayed drive folder.
   Use an unused destination name. Individual transfers are limited to
   256 MiB.

To move or copy within the drive, include the name in the full destination
path, such as `/Projects/Brief.pdf`. **Delete** affects the original on
the named drive. Check the confirmation carefully. Deleting a folder
can remove its entire contents. Some operations depend on provider
support for a reliable file revision or a writable folder.

To revoke access, turn off **Show in Files**. Locally saved copies remain.
After an interruption, refresh and check both locations before repeating
a change. See [Online Accounts](online-accounts.md) for provider limits.

### What each drive supports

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

Select an item on a supported drive and choose **Keep offline**. Review the
estimate and storage limit first. The default is 1,024 MiB per selection.
Choose a local parent folder for a visible working copy or let Files manage
the copy in private state. The destination name must be unused.

**Offline copies** shows the current state and opens the local copy.
**Sync now** checks both sides and transfers new files and edits where
the server supplies reliable revisions. Deletions are never propagated
automatically. Changed versions on both sides, missing files, weak revisions
or an uncertain upload require review. Check both copies before retrying.
If you edited a file during an upload, choose **Sync now** again to check
for newer edits. Files checks the last confirmed server revision before
uploading the next change.

**Pause** suspends updates. **Stop syncing** leaves the local and remote
copies in place. Choose **Forget selection** on a stopped item to remove
its sync record without deleting files. You can then select it again at
an unused location. **Free up space** removes only a verified, unchanged
managed copy.

### Resolve an offline conflict

Open **Offline copies**, choose the affected selection and click
**Review conflicts…**. Select a file to compare local and server sizes
and available modification times. Confirm one choice at a time.

| Choice | Synced file | Saved in **Earlier copies** |
| --- | --- | --- |
| **Keep both** | Server version | A separate pair of local and server versions |
| **Use local** | Local version uploaded to the drive | Previous server version |
| **Use server** | Server version downloaded to this computer | Previous local version |

Files checks both versions again before applying your choice. If either
changed, review again. An unconfirmed upload needs a manual **Sync now**.
If an item is missing, restore it to its original location and sync again,
or stop syncing the selection. Files never resolves a missing item by
deleting its other copy.

**Earlier copies** opens the recovery folder. For a folder you chose,
these copies stay beside the working copy.
Use **Local recovery** from the drive list to find private copies left after
freeing space, forgetting a selection or disconnecting an account.

**Sync offline copies automatically** is off by default. It controls one
user timer for all eligible selections, including while the window is
closed. Checks run about every 15 minutes during the desktop session.
They wait for a known unmetered connection and power status and defer
during sleep, low battery or power saving. Manual sync remains available.

Offline selections are limited to 1,024 entries, 128 folders and 256 MiB
per file. Choose a subfolder instead of the entire drive. Hidden files,
links and overlapping selections can prevent synchronization.
