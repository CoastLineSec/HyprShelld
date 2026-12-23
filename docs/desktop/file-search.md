# Choose which files to search

[User guide](../index.md) · [Launcher](../launcher.md)

## Search files and folders

### Choose what may be indexed

1. Open **Settings → Desktop & panels → Search & launcher → Files & folders** and select **Add folder**.
   Choose an existing folder you want to search, such as Documents, rather
   than your entire home or filesystem.
2. Add exclusions under **Literal root-relative exclusions**. For a root of
   Documents, `private` excludes its `private` child and descendants.
   `projects/private` excludes that specific subtree. Select **Exclude**.
3. Leave **Traversal and privacy** options off unless you need them.
4. Turn on **Search files and folders**, then select **Save folders**.
5. Wait for the index status. Search a filename in **Files**, a directory name
   in **Folders**, or use the compact Search bar.

Use a directory path without symbolic links. At least
one folder is required to enable search. Use the up/down and remove buttons to
organize the saved list. Up to 64 folders and 256 exclusions per folder are
supported. Smaller, non-overlapping selections are easier to maintain.

Enter paths relative to the selected root. Wildcards have no special meaning.
`*.pdf` does not mean all PDFs. Do not add a leading/trailing slash, `.` or `..`
path segment. An exclusion on one root does not exclude an independently
selected overlapping root. Review every selection containing private data.

The baseline index stores the basename, relative parent folder, file-or-folder
kind, size, modification time, and the root identity/exclusion policy needed to
maintain it. Names and relative parent paths are searchable without reading
contents. Absolute folder choices remain saved in your settings.

### Open a result

Select a file to open it with the system's associated application, or a folder
to open it in the file manager. Use **Show in Folder** to locate an item.
With a result focused, **Menu** or **Shift+F10** requests its secondary action
when one is available.

Searchd checks that the item is still allowed and present when you open it.
If it was moved, removed, or excluded since the search, refresh results rather
than repeatedly activating the old row. A system handler is required. Searchd
does not provide its own file viewer or file manager.

### Broaden filesystem access only when needed

These options start off. Choose **Save folders** to keep changes.

| Setting | What it allows |
| --- | --- |
| Include hidden items | Dot-prefixed files and folders inside selected roots, including hidden configuration and repositories |
| Follow symbolic links | Links whose resolved targets remain beneath the accepted root. Loops and disallowed targets are rejected |
| Include nested mounted filesystems | Other local filesystems mounted beneath a selected root |
| Allow remote and network filesystems | Filesystems normally excluded by the remote/virtual-filesystem policy. Reading a remote mount can contact its server |

These options are independent. Reaching a remote mount nested inside a root
may require both mount traversal and remote-filesystem access. Remote access
can be slow, unavailable, or reveal filenames to the mount's server. A local
index does not hide network-mounted source data from that server.

### Enable content or metadata search

All extracted sources default off. Scroll below the folder controls, select
only the sources you need, choose **Maximum extracted input size**, then
select **Save content indexing**. This is separate from **Save folders**.

- **Text and markup contents**, **Source-code contents**, and **PDF, ODF, and
  OOXML document contents** read supported file text.
- **Document title, author, subject, and keywords** reads only those four
  properties, independently of document text.
- **Photo, music, and video metadata** reads the descriptive fields listed
  [in the field reference](search-formats.md#media-types-and-fields).
- **Embedded GPS location** also allows place names and coordinates from
  supported photos. It requires media metadata and switches off when media
  metadata is turned off.
- **Textual user tags and extended attributes** reads only bounded text values from `user.*` attributes.
- **Show matched excerpts** displays short matching snippets. It requires at
  least one extracted source and starts off.

Extraction increases CPU use, storage, and rebuild time. It does not perform
OCR, execute macros or embedded objects, fetch external XML resources,
recursively unpack arbitrary archives, enrich results online, or send telemetry.
Document and media extraction is limited to the
[listed file types](search-formats.md#file-types-for-content-search). Textual user attributes
are independent.

[Manage or remove your index](search-index.md) · [Supported file types](search-formats.md)
