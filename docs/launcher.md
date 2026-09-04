# Launchd

Launchd is HyprShelld's applications-only, browse-first surface backed by the
native `hyprshelld-launchd` service. Open it from the Launcher button at the
start of the default bar or press **Super+Space**. Repeating the same action on
the same display closes it. Only one Launchd surface is presented at a time;
an explicit requested display wins, followed by the focused display and then
the first available display.

## Browse and filter

Choose **Favorites**, **All**, or one of the fixed Development, Internet,
Office, Graphics, Audio & Video, Games, System, Utilities, and Other categories.
Typing in the filter performs a bounded application-name and metadata query.
Exact, prefix, word-prefix, substring, and bounded subsequence matches are
ranked deterministically by Launchd, not re-sorted in QML.

Keyboard and pointer selection use the same application identity. Arrow keys
move through the responsive grid, Enter opens the selected application, and
Escape closes the surface. Applications that declare Desktop Entry actions
offer those actions in a secondary drawer. A successful activation closes
Launchd; a rejection leaves it open with the selection and a structured error
visible so it can be retried.

Declared actions use their localized Desktop Entry names. Their icon field is
intentionally empty in this version: GDesktopAppInfo exposes action IDs and
localized names but no action-icon accessor, and Launchd does not reparse action
groups through a second, potentially inconsistent implementation.

Launchd delegates Desktop Entry discovery and activation to the system GIO
implementation. This preserves standard visibility, localization, working
directory, field-code, D-Bus activation, terminal, and declared-action
semantics. The public interface accepts only a catalog desktop ID, an optional
declared action ID, and an optional bounded Wayland activation token. It never
exposes or accepts an `Exec` line, arbitrary arguments, a shell command, or a
Desktop Entry source path.

The current Quickshell 0.3 surface host does not expose a compositor-issued XDG
activation token, so the live surface uses the contract's empty optional-token
path. Launcher1 and the GIO adapter already validate and preserve a nonempty
token end to end for a future host API. Live acceptance must therefore verify
focus behavior for applications launched through the current empty-token path;
the UI does not claim token-backed focus activation in this release.

## Terminal entries

Launchd does not invent a terminal command or configurable flag. For a Desktop
Entry with `Terminal=true`, the pinned GIO implementation owns resolution and
returns `terminal-unavailable` when it cannot find a supported terminal.

The current Arch qualification uses GLib 2.88.3, Ghostty 1.3.1-2, and Kitty
0.48.2-1. This system has no `xdg-terminal-exec`. An isolated fake-executable
test proves that GLib selects Ghostty with its supported `-e` contract and that
the application arguments and activation token reach the child unchanged. The
same Kitty-only test fails closed as `terminal-unavailable` because GLib 2.88's
terminal fallback list does not include Kitty; Launchd deliberately does not
guess a Kitty adapter behind GIO. This limit affects `Terminal=true` entries,
not Kitty's ordinary `Terminal=false` application entry. The behavior is pinned
by `qualifiesCurrentArchGhosttyAndKittyTerminalResolution` in the Launchd GIO
adapter test and must be requalified when the supported GLib version changes.

## Favorites

Open **Settings → Launcher** to edit the ordered Favorites category. The page
uses the live Launchd catalog for its picker but writes only through the shared
HyprShelld configuration authority. Launchd observes that authority; it never
writes configuration itself.

You can add, remove, reorder, or replace favorites and save the complete draft
in one operation. At most 64 unique, valid desktop IDs are accepted. Reset
restores an empty list. If a saved ID is no longer installed, Settings preserves
and labels it instead of silently deleting it; replace or remove it explicitly.
Concurrent external changes are shown as a conflict with separate choices to
load the current list or keep the local draft.

The live Launchd surface omits missing IDs from its grid while retaining their
positions in saved configuration. Installing the matching Desktop Entry again
makes it available without recreating the favorite.

## Shared shell border

Launchd follows the shared shell border visibility and width used by the Bar.
Its border uses the same semantic theme color, so light, dark, and automatic
appearance changes keep both surfaces coordinated. A thicker Launcher border
does not consume the panel's content padding.

Open **Settings → Launcher** to see the current shared-border status and theme
color, then select **Open border settings** to reach the single writable control
on the Bar page. There is no separate Launcher override or custom color value;
this keeps one shell-border authority while preserving Launcher's responsive
panel shape.

## Availability and privacy

`hyprshelld-launchd.service` is a D-Bus-activatable user service and a member of
the main HyprShelld target. The shell health warning reports it separately as
**Application launcher**. While Launchd rebuilds its catalog, the UI shows a
loading state. If automatic monitoring fails, a retained complete catalog stays
available in a degraded state with manual refresh. If no safe catalog is
available, the surface reports the outage and Settings keeps saved favorite IDs
visible.

Launchd stores no query history, launch history, or frecency data. It searches
applications only; files, Settings controls, clipboard history, arbitrary
commands, and web search belong outside the Launchd boundary.

The 10,000-application warm-query performance gate and reproducible raw result
are recorded in [Launchd application-query performance qualification](launcher-performance-qualification.md).
The dark/light, responsive, RTL, and failure-state capture matrices—and the
remaining compositor-host checks—are recorded in
[Launchd visual qualification](launcher-visual-qualification.md).
The exact behaviors retained from, deferred beyond, or rejected from the
read-only HyprGlassShell reference are recorded in the
[Launcher legacy behavior disposition](launcher-legacy-behavior.md).

## Managed shortcut

The shipped **Super+Space** record has the stable ID
`hyprshelld.default.shell.launcher` and renders as the native Hyprland global
dispatcher `hyprshelld:launcher`. It participates in the same sparse default,
override, disable, and reset layers as every other managed shortcut. See
[Hyprland keybinding layers](hyprland-keybinding-layers.md) for persistence and
generated-Lua details.
