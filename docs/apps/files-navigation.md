# Navigate folders and split the window

[User guide](../index.md) · [Files](../files.md)

## Open a second pane

1. Press **F3** or choose **More actions → Open Split View**.
2. Open a different folder in each pane. Drag the divider to adjust their
   size. Each side remembers its history, selection and filter.
3. Click the source pane or switch with **Ctrl+F3**. Look for its accent line.
4. Select items. Check the destination in the right-click menu and choose
   **Copy to** (**Shift+F5**) or **Move to** (**Shift+F6**).
   [Review the transfer](files-transfers.md#review-transfers-and-resolve-conflicts) with **Ctrl+J**.

Press **F3** again to close the second pane.

## Find a folder

Pick a location in **Places**, or **File System** for `/`. Open a folder
with a double-click or **Enter**. Click part of the path to go back.
Press **Ctrl+L** to type a path like `~/Documents`. Relative paths start
in the current folder. **Esc** cancels.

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
| New tab or window | **Ctrl+T** or **Ctrl+N** |
| Next or previous tab | **Ctrl+Tab** or **Ctrl+Shift+Tab** |
| Close tab or last window | **Ctrl+W** |
| Reopen an eligible local tab | **Ctrl+Shift+T** |

A window holds up to 48 tabs and remembers up to 16 recently closed tabs.
The hidden files choice lasts for the session.

## Set startup preferences

Open **More actions → Files settings…** or press **Ctrl+,**.
Choose **Home**, another local folder or **Previous local tabs**.
Files uses Home if the selected folder is unavailable. Restoring tabs
includes the active tab and split panes, with the [usual exclusions](../files.md#choose-how-files-opens).
An explicit path takes priority. Switching modes clears saved tabs.

- **Open in Split View** starts new tabs with two panes. Choose **Automatic**,
  **Side by side** or **Top and bottom**. Small windows adapt to fit.
- With **Open with a single click**, use **Ctrl+click** to select an item.
- **Reset…** clears saved tabs and resets common defaults. It keeps pinned
  shares and folder-specific settings.

For opening folders from other apps, choose **Files** as your desktop
directory handler. **Show in Folder** works while Files is running if
another file manager hasn’t claimed FileManager1. You can also run
`hyprshelld-files ~/Documents`.

## Customize the view

Use the sort button beside the grid and list controls to change the view
or zoom. In list view, click a heading to sort, then again to reverse. **Folders first**
starts on. **More actions → View options…** changes columns, sorting and
layout. **Ctrl++** and **Ctrl+-** zoom from 75% to 200%. **Ctrl+0** resets.

Turn on **Remember individual folder views** to keep changes for up to
256 local folders. **Reset this folder** restores inherited choices. Hidden
paths, links and mounted shares use temporary views. Turning off remembering
pauses overrides. **Clear saved folder views** removes them.

## Copy a path or open a terminal

Right-click an item and choose **Copy Path**. For several items, **Copy
Paths** puts one absolute path per line on the clipboard. With nothing
selected, **Ctrl+Shift+C** copies the current folder's path.

Choose **Open in Terminal** on a folder to start there. On a file or empty
space it opens the containing folder. Files uses the desktop terminal
selected through `xdg-terminal-exec` when installed. Otherwise it uses
`TERMINAL` as an executable name or absolute path without arguments. If
that variable is empty, Files looks for Ghostty, then Kitty.
