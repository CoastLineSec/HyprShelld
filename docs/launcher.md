# Searchd launcher and Search bar

[User guide](index.md) · [Settings basics](settings.md)

Searchd opens applications, finds selected files and folders, takes you to
Settings, and sends a deliberate Web search to your browser. Choose a spacious
**Full launcher** or a compact **Search bar**. Both use the same preferences;
you do not need to configure two search systems.

Applications and the Web result are enabled by default. File and folder search,
all content and metadata extraction, and broader filesystem access start off.
Your files are not indexed until you choose folders and save an enabled
file-search configuration.

## Open Searchd

Searchd's visible interfaces require a running HyprShelld shell in an active
Hyprland session. See [Starting and stopping HyprShelld](managing.md) if the
shell is stopped. If the bar works but the launcher does not open, check
**Launcher** in **Settings → System → Desktop services**. The **Searchd** service
provides results to both launcher modes.

- Select the Launcher button on the bar to open your default interface.
- In **Settings → Desktop & panels → Search & launcher → Experience**, select **Open Full launcher** or
  **Open Search bar** to open either mode on the focused display without
  changing the default.
- Use **Super+Space** when the [managed shortcut](#managed-shortcut) is active.

Repeating the same open action on the same display closes Searchd. Requesting
the other mode switches the existing surface instead of opening a second one.
Without an explicitly selected display, it uses the focused display, then the
first available display. Press **Escape** or use the Close button to dismiss it.
Searchd also closes its launcher if Hyprland moves keyboard focus to another
window. Use **Super+Space** to reopen the default interface.

<a id="current-development-scope"></a>

## Choose an interface

### Full launcher: select a category first

The Full launcher opens on **Applications**. Select **Files**, **Folders**,
**Settings**, or **Web** before searching that source. There is no combined
All-sources search. Applications also has its own Favorites and app-category
browsing.

Select **Settings** and leave the query blank to browse all destinations, or
try a task such as `keyboard layout`, `saved credentials` or `system tray`.
Selecting a result opens the page or reveals a control. For example, the
**Full launcher button** result takes you to the button in Settings. You
choose whether to press it.

Enter a Hyprland option such as `decoration.blur.enabled` to open its module.
Search inside Settings to go directly to an option in the loaded catalog.

![Full launcher with an application grid and visibly selected Applications category.](assets/guides/searchd-full.png)

*Actual interface with sample applications. Select a top-level category to
change where the query searches.*

### Search bar: type across enabled sources

The Search bar shows separate **Applications → Files → Folders → Web**
sections. This order stays fixed even if sources finish at different times.
Settings results are not included.

![Compact Search bar showing separate application, file, folder, and Web results.](assets/guides/searchd-bar.png)

*Actual interface with sample data. File and folder search is enabled for this
example; it is off by default.*

**Enter in the query field** opens the first available result in section order.
If an earlier enabled source is still searching, Enter does nothing; it does
not jump to Web or arrange a delayed launch. Press Enter again after results
arrive, or deliberately select the Web result. Enter on a focused result
requests that result regardless of other sources still loading.

## Configure Searchd in Settings

Open **Settings → Desktop & panels → Search & launcher**. You can also open
that page from a terminal.

```bash
hyprshelld-settings --route settings.searchd
```

The page has four tabs:

- **Experience:** select **Full launcher** or **Search bar** under **Default
  interface**. This choice saves immediately.
- **Applications:** turn **Application results** on or off and edit Favorites.
  The switch saves immediately; Favorites use their own Save button.
- **Files & folders:** use **Save folders** for folder/traversal changes and
  **Save content indexing** for extracted sources, input size, and excerpts.
- **Web:** turn **Web search result** on or off and select **Search engine**.
  Both changes save immediately.

If a save fails, read the warning before continuing; a selected control is not
proof that it was saved. Conflicting Favorites or file-search changes offer
**Load newer** or **Keep draft**. Review before keeping a draft against the
newer saved values; changes are not merged automatically. General
[Settings guidance](settings.md) explains read-only controls and recovery.

## Browse and filter

In the Full launcher's **Applications** category:

1. Choose **Favorites**, **All**, or Development, Internet, Office, Graphics,
   Audio & Video, Games, System, Utilities, or Other.
2. Start typing to filter the selected application category. Search matches
   names and application-provided descriptive text, including partial names.
3. Select an app, or move through the grid with arrow keys and press **Enter**
   to open it.

For an app with additional actions, select its **More actions** button or
focus its tile and press **Menu** or **Shift+F10**. The drawer lists the actions
provided by that application, such as opening a new window; it does not invent
actions for apps that do not provide them. Arrow keys move within the drawer,
Enter or Space activates an action, and Escape closes the drawer first.

**Ctrl+F** returns focus to the query field. In the top-level source picker,
arrow keys change categories and **Tab** moves to the query field. **Down**
from the query enters the results. Result lists support **Home/End** and scroll
to the selected item.

A successful launch closes Searchd. A rejected request keeps it open with an
explanation, so you can retry or choose something else. Application visibility
and available actions follow the installed desktop entries; Searchd is not a
shell-command runner and does not search clipboard history.

## Favorites

1. Open **Settings → Desktop & panels → Search & launcher → Applications**.
2. Find an installed app in **Add applications** and select it.
3. Use the up/down buttons to change its position or **×** to remove it.
4. Select **Save favorites** to save the whole list in that order.

You can keep up to **64 unique applications**. **Restore defaults** immediately
resets Favorites to an empty list; it does not uninstall applications.

Missing applications stay listed in Settings as **Missing application ·
desktop ID preserved**. Select **Repair** and choose an installed replacement,
or remove the missing favorite and save. Searchd omits missing apps from the
grid without deleting their saved positions. Reinstalling the matching
application makes its favorite available again. Turning **Application results**
off also preserves the list.

## Search files and folders

### Choose what may be indexed

1. Open **Settings → Desktop & panels → Search & launcher → Files & folders** and select **Add folder**.
   Choose an existing folder you want to search, such as Documents, rather
   than your entire home or filesystem.
2. Add exclusions under **Literal root-relative exclusions**. For a root of
   Documents, `private` excludes its `private` child and descendants;
   `projects/private` excludes that specific subtree. Select **Exclude**.
3. Leave **Traversal and privacy** options off unless you need them.
4. Turn on **Search files and folders**, then select **Save folders**.
5. Wait for the index status. Search a filename in **Files**, a directory name
   in **Folders**, or use the compact Search bar.

The root must be a real directory, not a path through symbolic links. At least
one folder is required to enable search. Use the up/down and remove buttons to
organize the saved list. Up to 64 folders and 256 exclusions per folder are
supported; smaller, non-overlapping selections are easier to maintain.

Exclusions are literal paths relative to one selected root, not glob patterns:
`*.pdf` does not mean all PDFs. Do not add a leading/trailing slash, `.` or `..`
path segment. An exclusion on one root does not exclude an independently
selected overlapping root; review every selection containing private data.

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
than repeatedly activating the old row. A system handler is required; Searchd
does not provide its own file viewer or file manager.

### Broaden filesystem access only when needed

Every option below defaults off and is saved with **Save folders**:

| Setting | What it allows |
| --- | --- |
| Include hidden items | Dot-prefixed files and folders inside selected roots, including hidden configuration and repositories |
| Follow symbolic links | Links whose resolved targets remain beneath the accepted root; loops and disallowed targets are rejected |
| Include nested mounted filesystems | Other local filesystems mounted beneath a selected root |
| Allow remote and network filesystems | Filesystems normally excluded by the remote/virtual-filesystem policy; reading a remote mount can contact its server |

These options are independent. Reaching a remote mount nested inside a root
may require both mount traversal and remote-filesystem access. Remote access
can be slow, unavailable, or reveal filenames to the mount's server; a local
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
  [below](#media-types-and-fields).
- **Embedded GPS location** also allows place names and coordinates from
  supported photos. It requires media metadata and switches off when media
  metadata is turned off.
- **Textual user tags and extended attributes** reads bounded textual `user.*`
  attributes, not system, security, trusted, or non-text values.
- **Show matched excerpts** displays short matching snippets. It requires at
  least one extracted source and starts off.

Extraction increases CPU use, storage, and rebuild time. It does not perform
OCR, execute macros or embedded objects, fetch external XML resources,
recursively unpack arbitrary archives, enrich results online, or send telemetry.
Document and media extraction is limited to the
[listed file types](#file-types-for-content-search); textual user attributes
are independent.

## Maintain or remove the index

The **Files & folders** status card shows indexed files and folders, files
with content or metadata, stored size, last successful update, selected-folder
health, and skipped-item reasons. Content/metadata counts count each file once
per group, not each extracted field. Folder health may briefly be pending
after a settings change; retained counts are not reassigned to new folders.

| Status or action | What to do |
| --- | --- |
| Building the first index / Updating the index | Wait for completion; larger folders or enabled extraction take longer |
| Index ready | The current index and automatic watches are available |
| Changes may be delayed | Automatic watch coverage is incomplete; use **Rescan now** to catch up |
| Index partially available | Review folder health and skipped reasons; valid indexed items may still be usable |
| Indexing failed | Correct the reported access, folder, storage, or extraction problem and select **Retry** |
| Rescan now | Refresh using the saved folders and privacy policy |
| Rebuild index | Explicitly reprocess every supported field using the saved policy |

Ordinary updates watch selected trees and rebuild after changes. Rescan,
Rebuild, and safe increases in search scope prepare a replacement index while
the last usable results remain available; new results appear once it is ready.
Privacy-tightening saves immediately withhold affected results or fields while
the replacement is built. Large or unreadable files can be skipped without
stopping application search. Rebuilding is not secure erasure.

### Stop searching without deleting stored data

Turn **Search files and folders** off and select **Save folders**. This stops
traversal, watches, and file/folder results, but retains the stored index.
Changing folders while search is off does not turn it on. The shell starts Searchd on startup and resumes indexing if enabled. Stopping
the shell or Searchd stops indexing. Use the saved off switch to keep indexing
off across shell starts.

### Delete the stored index

The database is stored at
`$XDG_CACHE_HOME/hyprshelld/searchd/filesystem.sqlite3`, normally
`~/.cache/hyprshelld/searchd/filesystem.sqlite3`. Treat it as private: it can
contain names, paths, and any content or metadata you enabled. Do not share
the database as a routine diagnostic attachment.

Select **Delete stored index**, read the confirmation, then confirm. This
removes Searchd's database and companion files, **not your source files or
folders**. Saved folders and privacy choices remain. If indexing is still
enabled, a later **Retry**, **Rescan now**, **Rebuild index**, or saved indexing
configuration change can build a new index. To keep indexing off, save the off
switch before deleting.

Use this action instead of manually deleting files while the search service
is running.

Deletion is not forensic erasure: copies may remain in backups, filesystem
snapshots, or storage-device history. Turning off a sensitive source removes
its derived searchable data through replacement, but is likewise not a promise
to erase external copies.

### Reset file-search preferences

**Restore all defaults** resets both file-search groups immediately: search
off, no selected folders, all traversal/content/metadata options off, excerpts
off, and the **5 MiB** input limit. Resetting preferences is not deleting the
retained index. Use the separate confirmed deletion action when needed.

## Web search

1. Open **Settings → Desktop & panels → Search & launcher → Web**.
2. Keep or enable **Web search result** and choose **Search engine**.
3. In the Full launcher select **Web**, type a query, then activate its result.
   In the Search bar, deliberately select the final Web row to search online.

The engines are **DuckDuckGo** (default), **Google**, **Microsoft Bing**,
**Brave Search**, **Startpage**, **Ecosia**, **Yahoo**, **Qwant**, **Kagi**, and
**Mojeek**. Searchd does not silently switch engines if one is unavailable.
Kagi sign-in or subscription, when required, is handled in your browser;
Searchd stores no provider credentials.

Typing creates only a local result row: no network suggestions, DNS lookup,
or browser request occurs. Activating the Web result opens the encoded query
using your system's default Web handler. That browser and search provider then
apply their own history, account, and privacy settings. Searchd adds no affiliate
or browser-attribution parameters. Custom URL templates are not supported.

In **Experience**, **Restore interface and provider defaults** immediately
restores Full launcher, enabled Applications and Web, and DuckDuckGo. It does
not reset Favorites or file-search preferences.

## Shared shell border

Both Searchd interfaces follow the Bar's shared border visibility, width, and
theme color. A thicker border surrounds the content box without consuming its
padding. In **Settings → Desktop & panels → Search & launcher → Experience**, select **Open border settings**
to edit the shared controls on the [Bar page](bar.md). There is no separate
Searchd border override. [Colors](colors.md) and [Appearance](appearance.md)
control the shared palette and light/dark presentation.

## Availability and privacy

Searchd keeps no query, launch, clipboard, or frequency-based usage history.
Queries, filenames, paths, extracted metadata, and excerpts are not written to
its journals. Enabled extracted content and metadata are stored in its local
index; excerpts are generated for results and not persisted. This does not
suppress history in applications you launch or in your browser.

Application, file/folder, Settings, and Web searches fail independently. If a
catalog refresh fails, Searchd can show the last usable catalog with a warning.
Use **Retry** to request a fresh application catalog. If no catalog is available,
the outage is shown while Settings preserves Favorites. An unavailable
configuration service makes preferences read-only rather than discarding them.

For a missing app, check the selected category, **Application results** switch,
and whether its normal desktop entry is installed and visible in your session.
For missing files, check saved folders, exclusions, off switches, file type/input
limits, and the status card before broadening access. **Retry** on a query error
repeats that query without opening a result.

If an app opens behind another window, bring it forward with your normal
window-switching controls; foreground focus is not guaranteed.
For general service, save, and recovery errors, see
[Troubleshooting](troubleshooting.md).

## Terminal entries

Some application entries request a terminal with `Terminal=true`. Their
terminal is selected by the system's GIO desktop integration, not a Searchd
terminal preference. If the launcher reports that a terminal is unavailable,
check that a terminal supported by that system integration is installed.

A terminal can open normally as an application yet not be recognized by your
desktop integration for other apps' `Terminal=true` requests. Resolution
depends on the installed desktop libraries and terminal integration; Searchd
does not guess custom command-line flags to work around that resolver.

## File types for content search

Extensions are matched case-insensitively. Unlisted formats receive no text or
media extraction; Searchd does not infer a listed type from an unlisted file's
contents. Names still work, as do independently enabled textual user attributes.

| Source | Exact extensions |
| --- | --- |
| Text and markup contents | `.txt`, `.text`, `.md`, `.markdown`, `.csv`, `.tsv`, `.json`, `.xml`, `.html`, `.htm`, `.xhtml` |
| Document contents and independently selectable properties | `.pdf`, `.odt`, `.ods`, `.odp`, `.docx`, `.xlsx`, `.pptx` |

**Source-code contents** supports `.c`, `.h`, `.cc`, `.cpp`, `.cxx`, `.hh`,
`.hpp`, `.hxx`, `.m`, `.mm`, `.cs`, `.java`, `.kt`, `.kts`, `.swift`, `.go`,
`.rs`, `.zig`, `.py`, `.pyw`, `.rb`, `.php`, `.pl`, `.pm`, `.lua`, `.js`,
`.jsx`, `.mjs`, `.cjs`, `.ts`, `.tsx`, `.qml`, `.sh`, `.bash`, `.zsh`, `.fish`,
`.ps1`, `.css`, `.scss`, `.sass`, `.less`, `.sql`, `.cmake`, `.dart`, `.ex`,
`.exs`, `.erl`, `.hrl`, `.clj`, `.cljs`, `.scala`, `.r`, `.jl`, `.vim`, `.asm`,
`.s`, `.v`, `.sv`, `.vhd`, and `.vhdl`. YAML and TOML contents are not indexed.

Document properties contain only **title, author, subject, and keywords**.
Scanned-image PDFs are not OCRed; encrypted documents are skipped. A supported
extension does not guarantee every damaged or unusually large document can be
read.

### Media types and fields

| Family | Exact extensions |
| --- | --- |
| Photos | `.jpg`, `.jpeg`, `.tif`, `.tiff`, `.png`, `.webp` |
| Music | `.mp3`, `.flac`, `.ogg`, `.oga`, `.opus`, `.m4a`, `.wav` |
| Video | `.mp4`, `.m4v`, `.mov`, `.mkv`, `.webm` |

Descriptive fields are **title, subtitle, description, comment, creator,
album-artist, album, composer, genre, date, copyright, keywords, camera-make,
camera-model, and lens**. Not every format supplies every field.

The separate location option permits **location-name, city, state, country,
gps-latitude, gps-longitude, and gps-altitude**, only for the six photo types.
It can expose places even when filenames do not; it is not needed for ordinary
descriptive metadata search.

### Size and extraction limits

**Maximum extracted input size** offers **1, 5, 10, or 25 MiB per file**;
**5 MiB** is the default. This bounds document and media readers; textual user
attributes have their own limits below, independent of source-file size.
Other safety limits are fixed. A code unit below is
a UTF-16 text unit; some characters use two, so these are not byte limits.
Files or fields that exceed bounds are truncated or skipped and reported in
the indexing diagnostics.

The name index is also bounded to two million entries and 128 directory levels.
If indexing reports a resource or depth limit, select narrower folders rather
than expecting the whole filesystem to fit in one index.

| Area | Limit |
| --- | --- |
| Basename | 4,096 UTF-8 bytes |
| Extracted document text | 1,048,576 code units |
| Each document-property value | 4,096 code units |
| PDF pages | 2,048 |
| Document archive | 8 MiB per entry; 32 MiB expanded; 4,096 total and 512 relevant entries |
| Media metadata | 4,096 code units per value; 32,768 per descriptive or location aggregate |
| Textual user attributes | 64 names; 16 KiB name list; 255 bytes per name; 4 KiB per value; 64 KiB values per file; 65,536 flattened code units |
| All extraction for one file | Two seconds including helper startup; 512 MiB address space and 8 MiB output |
| Matched excerpt | 240 code units; not stored |

A parser timeout or failure skips that extraction without stopping Applications.
These limits contain parser faults and resource use; they are not a guarantee
that opening an indexed document in another application is safe.

## Managed shortcut

The shipped **Super+Space** binding opens the default interface. Starting the
shell leaves your active keymap in place. On stock Hyprland 0.57.2, check
`hyprctl binds` for conflicts and `hyprctl globalshortcuts` for
`hyprshelld:launcher`. If the chord is free and you maintain your own Lua
configuration, you can bind it in `hyprland.lua`.

```lua
hl.bind("SUPER + space", hl.dsp.global("hyprshelld:launcher"))
```

For configurations managed by HyprShelld, see
[Shortcuts and submaps](keyboard-shortcuts.md) to change, disable, or reset
the binding. Managed shortcut changes may require the next normal sign-in.

Under **Settings → Desktop & panels → Search & launcher → Experience**, **Open Full launcher** and **Open Search bar**
work with either a Lua or a Hyprlang configuration. You can also open either
interface from a terminal. With a Lua configuration, use one of these commands.

```bash
hyprctl dispatch 'hl.dsp.global("hyprshelld:full-launcher")'
hyprctl dispatch 'hl.dsp.global("hyprshelld:search-bar")'
hyprctl dispatch 'hl.dsp.global("hyprshelld:launcher")'
```

With a Hyprlang configuration, use `hyprctl dispatch global hyprshelld:search-bar`
or substitute `hyprshelld:full-launcher` or `hyprshelld:launcher`.
In either format, `hyprshelld:launcher` opens the saved default. The actions
require the running shell's registered global shortcuts. You can use the same
action names for custom shortcuts without changing the default interface.

Related: [Bar and workspaces](bar.md) · [Settings](settings.md) ·
[Troubleshooting](troubleshooting.md) · [User guide](index.md)
