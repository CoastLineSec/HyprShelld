# Refresh or clear the search index

[User guide](../index.md) · [Launcher](../launcher.md)

## Maintain or remove the index

The **Files & folders** status card shows indexed files and folders, files
with content or metadata, stored size, last successful update, selected-folder
health, and skipped-item reasons. Each file counts once per group, regardless of how many fields matched. Folder health may briefly be pending
after a settings change. Retained counts are not reassigned to new folders.

| Status or action | What to do |
| --- | --- |
| Building the first index / Updating the index | Wait for completion. Larger folders or enabled extraction take longer |
| Index ready | The current index and automatic watches are available |
| Changes may be delayed | Search is waiting to refresh or cannot watch every folder. When watch capacity runs out, Searchd checks for changes after 30 seconds, then doubles the wait up to 30 minutes. A costly build can extend this to ten times its duration. Use **Rescan now** to catch up immediately |
| Index partially available | Review folder health and skipped reasons. Valid indexed items may still be usable |
| Indexing failed | Correct the reported access, folder, storage, or extraction problem and select **Retry** |
| Rescan now | Refresh using the saved folders and privacy policy |
| Rebuild index | Explicitly reprocess every supported field using the saved policy |

Ordinary updates watch selected trees and rebuild after changes. Rescan,
Rebuild, and safe increases in search scope prepare a replacement index while
the last usable results remain available. Reverting
a broader selection keeps those results available through a failed refresh.
New results appear once the replacement is ready.
Privacy-tightening saves immediately withhold affected results or fields while
the replacement is built. Large or unreadable files can be skipped without
stopping application search. Rebuilding is not secure erasure.

Unreadable or oversized folders alone do not cause repeated scans. Missing
folders are checked for availability before another scan. Searches that
notice a changed folder during recovery share the build already in progress. After a storage
failure, Searchd checks free space on the cache drive before trying again.
It waits for at least 16 MiB or 10% of additional space, whichever is larger,
relative to the smaller of the initial free space and the peak temporary
index size. Select **Retry** to try immediately.

### Stop searching without deleting stored data

Turn **Search files and folders** off and select **Save folders**. This stops
traversal, watches, and file/folder results, but retains the stored index.
Changing folders while search is off does not turn it on. The shell starts Searchd on startup and resumes indexing if enabled. Stopping
the shell or Searchd stops indexing. Use the saved off switch to keep indexing
off across shell starts.

### Delete the stored index

The database is stored at
`$XDG_CACHE_HOME/hyprshelld/searchd/filesystem.sqlite3`, normally
`~/.cache/hyprshelld/searchd/filesystem.sqlite3`. Keep the database private. It can
contain names, paths, and any content or metadata you enabled. Do not share
the database as a routine diagnostic attachment.

If a search finds the cache folder missing or unsafe, Searchd withdraws the
index and retries in the background. It recreates a missing private folder
and refuses to follow a link.

Select **Delete stored index**, read the confirmation, then confirm. This
removes Searchd's database and companion files, **not your source files or
folders**. Saved folders and privacy choices remain. If indexing is still
enabled, a later **Retry**, **Rescan now**, **Rebuild index**, or saved indexing
configuration change can build a new index. To keep indexing off, save the off
switch before deleting.

Use this action instead of manually deleting files while the search service
is running.

Backups and filesystem snapshots may still contain copies of the old index after you delete it or disable a source.

### Reset file-search preferences

**Restore all defaults** immediately removes the folder selections, turns off file search, traversal, extraction and excerpts, and restores the **5 MiB** input limit. Delete the retained index separately if you want to remove the stored results.
