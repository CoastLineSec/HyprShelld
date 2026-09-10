# Searchd launcher and Search bar

Searchd provides two interfaces backed by the same native
`hyprshelld-searchd` service. The **Full launcher** is a category-driven control
panel; the compact **Search bar** automatically searches enabled sources in
separate sections. `hyprshelld-surfaced` owns both presentations, their focus,
and output routing.

The Launcher button and **Super+Space** use the default interface selected in
**Settings → Searchd**. The `hyprshelld:full-launcher` and
`hyprshelld:search-bar` global dispatchers remain available for explicit custom
shortcuts. The **Experience** tab also provides **Open Full launcher** and
**Open Search bar** actions so either mode can be opened immediately without
changing the default. Repeating the same action on the same display closes it.
Searchd reuses one surface window when the requested mode changes, and never
leaves a second hidden launcher behind. An explicit requested display wins,
followed by the focused display and then the first available display.

On Hyprland 0.56.2 with Lua configuration, the corresponding terminal commands
use a single Lua dispatcher expression:

```bash
hyprctl dispatch 'hl.dsp.global("hyprshelld:full-launcher")'
hyprctl dispatch 'hl.dsp.global("hyprshelld:search-bar")'
hyprctl dispatch 'hl.dsp.global("hyprshelld:launcher")'
```

Settings uses the same fixed expressions after checking the registered global
shortcuts. The old `dispatch global NAME` syntax is not valid for Lua
configuration; see the official [hyprctl dispatch documentation](https://wiki.hypr.land/configuring/core/advanced-configuration/using-hyprctl/#dispatch).

## Current development scope

The compact Search bar runs enabled local providers concurrently and presents
them in the fixed order **Applications → Files → Folders → Web**. Settings
results never appear there. Provider-local scores are not blended across
sections, and a failed or disabled provider cannot reorder the others.

Enter in the query field activates the first available result in that order.
If an earlier enabled provider is still searching, Enter does nothing: it
does not skip to Web or queue an activation for later. Press Enter again after
the local results arrive, or deliberately select the Web row to search there.
A focused result row always activates that row, even while other providers
are still searching.

The Full launcher exposes exactly **Applications**, **Files**, **Folders**,
**Settings**, and **Web** at its top level. The user deliberately selects one
of them, and every query is restricted to that visible source; there is no
automatic All-providers mode. Applications remains the initial source and
retains Favorites and its inner application categories.

Arrow keys in the source picker move between categories without taking focus
away from it; Tab moves to the query field. Result-list arrows and Home/End
scroll to the selected result, including rows outside the current viewport.
Query errors offer Retry without changing the query or opening a result.
Applications Retry refreshes the actual catalog before repeating the search.

File and folder traversal stays off until informed opt-in and at least one
selected root. The baseline index stores and searches bounded local names and
operational fields. Hidden entries, symlink traversal, nested mounts, remote
filesystems, text/markup content, source-code content, PDF/ODF/OOXML document
content, document title/author/subject/keywords, media metadata, embedded GPS
location, textual `user.*` extended attributes, and matched excerpts are
independent, default-off controls. GPS location requires media metadata and is
forced off with it. The exact media extension allowlist is `.jpg`, `.jpeg`,
`.tif`, `.tiff`, `.png`, `.webp`, `.mp3`, `.flac`, `.ogg`, `.oga`, `.opus`,
`.m4a`, `.wav`, `.mp4`, `.m4v`, `.mov`, `.mkv`, and `.webm`; embedded GPS
applies only to the six photo extensions. Extended attributes are bounded text from files already
authorized by the root and traversal policy. Extracted input is bounded to the
selected 1, 5, 10, or 25 MiB per-file limit, with 5 MiB as the default. Excerpts
cannot be enabled without an extracted source. Settings lists the exact
supported extensions and fields rather than implying universal document
support.

Searchd supervises extraction in short-lived internal helper processes. All
enabled extractors share one two-second per-file deadline, including helper
startup; cancellation or expiry stops the helper even inside native parsing.
Each helper is limited to 512 MiB of address space and 8 MiB of protocol output,
cannot create network sockets or child processes, and receives only the
already-authorized file descriptor. A parser crash, timeout, or resource failure
is reported for that file without stopping Applications or later indexing.
Native diagnostics and partial failed results are discarded. This is fault and
resource isolation, not a filesystem security sandbox. Extraction stays off by
default.

The visible version-1 media field allowlist is `title`, `subtitle`,
`description`, `comment`, `creator`, `album-artist`, `album`, `composer`,
`genre`, `date`, `copyright`, `keywords`, `camera-make`, `camera-model`, `lens`,
`location-name`, `city`, `state`, `country`, `gps-latitude`, `gps-longitude`, and
`gps-altitude`; the final seven fields require the separate location option.
Settings also discloses the fixed extractor bounds: a 4,096-byte UTF-8 basename,
1,048,576-code-unit document text, 4,096-code-unit document-property values,
2,048 PDF pages, 8 MiB per archive entry, 32 MiB expanded per archive, 4,096
total and 512 relevant archive entries, 4,096 code units per media value, and
32,768 code units per media aggregate. User attributes are limited to 64 names,
a 16 KiB name list, 255 bytes per name, 4 KiB per value, 64 KiB of values per
file, and 65,536 code units of flattened text. All extractors share a two-second
per-file budget; optional excerpts are capped at 240 code units and are not
persisted.

Searchd reports its committed generation, total file/folder counts, distinct
files-with-content and files-with-metadata counts, per-configured-root health,
storage size, last update, skipped items, and maintenance state. A file is
counted once per extracted aggregate even when it contributes several fields.
Per-folder health is shown only for the exact saved folder configuration;
while Searchd catches up, Settings explains that updated health is pending.
Changing folders while indexing is off does not relabel old per-folder counts,
and the retained index totals remain visible for the separate Delete action.
Content and properties are extracted locally into the private SQLite index;
Searchd performs no OCR, executable document content, network enrichment, or
telemetry. Safe policy broadening and manual Rescan/Rebuild build a replacement
generation while the last committed results remain searchable; newly eligible
results appear only after the replacement commits. Privacy-tightening changes
revoke affected fields immediately while their replacement is built. Searchd installs bounded recursive
filesystem watches before building the matching generation, then automatically
rebuilds after a short debounce when a watched tree changes. A completely
indexed and watched generation reports **Ready**; incomplete watch coverage is
honestly reported as **Changes may be delayed** so **Rescan now** remains an
explicit catch-up path.

**Rescan now** is the ordinary catch-up action. **Rebuild index** is a distinct,
deeper explicit request to reprocess every supported field. Both currently use
the safe full replacement-generation primitive and leave the lifecycle snapshot
as the authority for completion. Rebuild is not a secure-erasure action; stored
index deletion remains separate and confirmation-gated.

Settings search uses a build-checked catalog of authored destinations and
control anchors. Result rows carry opaque capabilities instead of route IDs,
QML filenames, or commands. File and folder rows likewise carry no actionable
path; Open and Show in folder resolve a short-lived, caller-bound capability
inside Searchd and revalidate the configured root.

The fixed Web list is DuckDuckGo, Google, Microsoft Bing, Brave Search,
Startpage, Ecosia, Yahoo, Qwant, Kagi, and Mojeek, with DuckDuckGo as the
default. Typing constructs only a local display row. Searchd opens the encoded
query in the default browser only after explicit activation. No DMS source,
schema, controller, service, or implementation is used.

## Configure Searchd in Settings

Open **Settings → Searchd**. **Experience** chooses the default Full launcher
or Search bar; its two Open buttons let you try either without changing that
choice. **Applications** can turn application results off without discarding
your saved Favorites.

Under **Files & folders**, add and order explicit folders. Exclusions are
literal root-relative prefixes, such as `.git` or `projects/private`, not
shell glob patterns. Enabling file search requires at least one folder.
Folders, exclusions, and traversal policy are saved together; content and
metadata indexing has a separate save action. A conflicting saved change
requires review, not an automatic merge.

The baseline name index records each basename, root-relative parent folder,
file-or-directory kind, size, modification time, and the selected-root
identity and exclusion policy needed to maintain it. Optional extracted
contents and metadata are separate from these operational fields.

Turning the file-search master off stops traversal, watching, and file/folder
results but retains the stored index. **Delete stored index** is a separate
confirmed action, not forensic erasure. **Restore all defaults** resets both
folder/traversal and extraction preferences: search off, no roots, every
traversal/content/metadata option off, excerpts off, and a 5 MiB per-file limit.
Resetting preferences is not deleting the retained index.

The **Web** tab enables the explicit browser result and selects its engine.
DuckDuckGo is the default; Kagi authentication, if required, stays in the
browser. No provider is contacted while you type.

## Browse and filter

Choose **Favorites**, **All**, or one of the fixed Development, Internet,
Office, Graphics, Audio & Video, Games, System, Utilities, and Other categories.
Typing in the filter performs a bounded query over application names and safe
Desktop Entry display metadata.
Exact, prefix, word-prefix, substring, and bounded subsequence matches are
ranked deterministically by Searchd, not re-sorted in QML.

Keyboard and pointer selection use the same application identity. Arrow keys
move through the responsive grid, Enter opens the selected application, and
Escape closes the surface. Applications that declare Desktop Entry actions
offer those actions in a secondary drawer. A successful activation closes
the Full launcher; a rejection leaves it open with the selection and a
structured error visible so it can be retried.

Declared actions use their localized Desktop Entry names. Their icon field is
intentionally empty in this version: GDesktopAppInfo exposes action IDs and
localized names but no action-icon accessor, and Searchd does not reparse action
groups through a second, potentially inconsistent implementation.

Searchd delegates Desktop Entry discovery and activation to the system GIO
implementation. This preserves standard visibility, localization, working
directory, field-code, D-Bus activation, terminal, and declared-action
semantics. The public interface accepts only a catalog desktop ID, an optional
declared action ID, and an optional bounded Wayland activation token. It never
exposes or accepts an `Exec` line, arbitrary arguments, a shell command, or a
Desktop Entry source path.

The current Quickshell 0.3.1 surface host does not expose a compositor-issued XDG
activation token, so the live surface uses the contract's empty optional-token
path. Search1 and the GIO adapter already validate and preserve a nonempty
token end to end for a future host API. Live acceptance must therefore verify
focus behavior for applications launched through the current empty-token path;
the UI does not claim token-backed focus activation in this release.

## Terminal entries

Searchd does not invent a terminal command or configurable flag. For a Desktop
Entry with `Terminal=true`, the pinned GIO implementation owns resolution and
returns `terminal-unavailable` when it cannot find a supported terminal.

The current Arch qualification uses GLib 2.88.3, Ghostty 1.3.1-2, and Kitty
0.48.2-1. This system has no `xdg-terminal-exec`. An isolated fake-executable
test proves that GLib selects Ghostty with its supported `-e` contract and that
the application arguments and activation token reach the child unchanged. The
same Kitty-only test fails closed as `terminal-unavailable` because GLib 2.88's
terminal fallback list does not include Kitty; Searchd deliberately does not
guess a Kitty adapter behind GIO. This limit affects `Terminal=true` entries,
not Kitty's ordinary `Terminal=false` application entry. The behavior is pinned
by `qualifiesCurrentArchGhosttyAndKittyTerminalResolution` in the Searchd GIO
adapter test and must be requalified when the supported GLib version changes.

## Favorites

Open **Settings → Searchd → Applications** to edit the ordered Favorites
category. The page uses the live Searchd catalog for its picker but writes only
through the shared HyprShelld configuration authority. Searchd observes that
authority; it never writes configuration itself.

You can add, remove, reorder, or replace favorites and save the complete draft
in one operation. At most 64 unique, valid desktop IDs are accepted. Reset
restores an empty list. If a saved ID is no longer installed, Settings preserves
and labels it instead of silently deleting it; replace or remove it explicitly.
Concurrent external changes are shown as a conflict with separate choices to
load the current list or keep the local draft.

The live Full launcher omits missing IDs from its grid while retaining their
positions in saved configuration. Installing the matching Desktop Entry again
makes it available without recreating the favorite.

## Shared shell border

The Full launcher follows the shared shell border visibility and width used by
the Bar. Its border uses the same semantic theme color, so light, dark, and
automatic appearance changes keep both surfaces coordinated. A thicker Launcher
border does not consume the panel's content padding.

Open **Settings → Searchd → Experience** to see the current shared-border
status and theme color, then select **Open border settings** to reach the single
writable control on the Bar page. There is no separate Launcher override or
custom color value; this keeps one shell-border authority while preserving
Launcher's responsive panel shape.

## Availability and privacy

`hyprshelld-searchd.service` is a D-Bus-activatable user service and a member of
the main HyprShelld target. The shell health warning reports it as **Searchd**.
While Searchd rebuilds its application catalog, the UI shows a
loading state. If automatic monitoring fails, a retained complete catalog stays
available in a degraded state with manual refresh. If no safe catalog is
available, the surface reports the outage and Settings keeps saved favorite IDs
visible.

Applications, files/folders, Settings routes, and Web have independent bounded
action queues as well as independent query work. A slow browser or file-manager
handler cannot consume the application's launch capacity. Saturation is
reported for the affected provider, and its capacity returns when its pending
work finishes.

Searchd stores no query history, launch history, or frecency data. Public
activation accepts typed catalog identities or opaque request-bound result
capabilities, never arbitrary commands, caller-provided file paths, Settings
routes, or URL templates. Clipboard and command search are outside the product
boundary. Local typing performs no network request; Web access occurs only when
the explicit Web result is activated.

For service or configuration errors, see [Troubleshooting](troubleshooting.md).

## File types for content search

Content indexing is a separate draft and every source defaults off. **Text and
markup contents** supports exactly `.txt`, `.text`, `.md`, `.markdown`, `.csv`,
`.tsv`, `.json`, `.xml`, `.html`, `.htm`, and `.xhtml`. **Source-code contents**
supports exactly `.c`, `.h`, `.cc`, `.cpp`, `.cxx`, `.hh`, `.hpp`, `.hxx`, `.m`,
`.mm`, `.cs`, `.java`, `.kt`, `.kts`, `.swift`, `.go`, `.rs`, `.zig`, `.py`,
`.pyw`, `.rb`, `.php`, `.pl`, `.pm`, `.lua`, `.js`, `.jsx`, `.mjs`, `.cjs`,
`.ts`, `.tsx`, `.qml`, `.sh`, `.bash`, `.zsh`, `.fish`, `.ps1`, `.css`, `.scss`,
`.sass`, `.less`, `.sql`, `.cmake`, `.dart`, `.ex`, `.exs`, `.erl`, `.hrl`,
`.clj`, `.cljs`, `.scala`, `.r`, `.jl`, `.vim`, `.asm`, `.s`, `.v`, `.sv`,
`.vhd`, and `.vhdl`. Unlisted extensions remain name-only.

**Document contents** extracts text from exactly `.pdf`, `.odt`, `.ods`, `.odp`,
`.docx`, `.xlsx`, and `.pptx`. **Document properties** independently stores and
searches only title, author, subject, and keywords from those same seven types.
Scanned-image PDFs are not OCRed and encrypted documents are skipped. The exact
per-file input choices are 1, 5, 10, or 25 MiB; 5 MiB is the default. Matched
excerpts default off and can be enabled only when at least one extracted source
is selected.

## Managed shortcut

The shipped **Super+Space** record has the stable ID
`hyprshelld.default.shell.launcher` and renders as the native Hyprland global
dispatcher `hyprshelld:launcher`, which opens the selected default Searchd
interface. It participates in the same sparse default,
override, disable, and reset layers as every other managed shortcut. See
[Shortcuts and submaps](keyboard-shortcuts.md) to change or reset a binding.

Return to the [User guide](index.md).
