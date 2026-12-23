# Find and preview files

[User guide](../index.md) · [Files](../files.md)

Looking for a photo you just saved? Press **Ctrl+F**, choose **Images**
and **Last 7 days**, then open a result and press **Space**.

## Find files and save locations

Press **/** to filter the loaded names in the current pane. Type part of a
name, then press **Enter** to return to the matching items. **Escape** clears
the filter. Files clears it when you open a different folder or when it
would hide an item you just created or renamed.

In Files settings, **Filtering and search** controls the default type and
date for recursive searches. Press **Ctrl+F** to search the current folder and its subfolders. Enter a
name, choose **Type** or **Modified**, or combine all three. Under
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

## Open a document

Double-click a document or press **Enter** to use its associated application.
For a one-time choice, select **Open with…** in the bottom bar or right-click
the item. Choose a compatible installed application. Your desktop's defaults
stay unchanged. Files does not run desktop launchers or start programs from
the file list. Executable text scripts open as text.

Files follows **Simple**, **Fluid**, **Structured** and **Precise** in
**Settings → Appearance → Control style**. It uses local folders and the
paths already available on your system. Connecting a drive in
[Online Accounts](../online-accounts.md) does not add a location or start a sync.

## Share a file with Email

Open a draft in [Emaild](email-attachments.md) and drag
the local files into the draft. For a file on an online drive, save a
local copy first. Review the attachments in Email before sending.

After saving attachments from Email, choose **Show in Folder**. When Files
is running and handles the desktop reveal request, it selects the saved
copies in their destination folder.
