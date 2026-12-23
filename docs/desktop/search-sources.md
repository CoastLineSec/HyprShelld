# Web, terminal apps and shortcuts

[User guide](../index.md) · [Launcher](../launcher.md)

## Web search

1. Open **Settings → Desktop & panels → Search & launcher → Web**.
2. Keep or enable **Web search result** and choose **Search engine**.
3. In the Full launcher select **Web**, type a query, then activate its result.
   In the Search bar, deliberately select the final Web row to search online.

The engines are **DuckDuckGo** (default), **Google**, **Microsoft Bing**,
**Brave Search**, **Startpage**, **Ecosia**, **Yahoo**, **Qwant**, **Kagi**, and
**Mojeek**. Searchd does not silently switch engines if one is unavailable.
Kagi sign-in or subscription, when required, is handled in your browser.
Searchd stores no provider credentials.

Searchd builds the Web result locally as you type. Activating the Web result opens the encoded query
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
to edit the shared controls on the [Bar page](../bar.md). There is no separate
Searchd border override. [Colors](../colors.md) and [Appearance](../appearance.md)
control the shared palette and light/dark presentation.

## Availability and privacy

Searchd keeps no query, launch, clipboard, or frequency-based usage history.
Queries, filenames, paths, extracted metadata, and excerpts are not written to
its journals. Enabled extracted content and metadata are stored in its local
index. Excerpts are generated for results and not persisted. This does not
suppress history in applications you launch or in your browser.

Application, file/folder, Settings, and Web searches fail independently. If a
catalog refresh fails, Searchd can show the last usable catalog with a warning.
Use **Retry** to request a fresh application catalog. If no catalog is available,
the outage is shown while Settings preserves Favorites. An unavailable
configuration service leaves preferences intact and read-only.

For a missing app, check the selected category, **Application results** switch,
and whether its normal desktop entry is installed and visible in your session.
For missing files, check saved folders, exclusions, off switches, file type/input
limits, and the status card before broadening access. **Retry** on a query error
repeats that query without opening a result.

If an app opens behind another window, bring it forward with your normal
window-switching controls. Foreground focus is not guaranteed.
For general service, save, and recovery errors, see
[Troubleshooting](../troubleshooting.md).

## Terminal entries

Some application entries request a terminal with `Terminal=true`. Their
terminal comes from the system's GIO desktop integration. If the launcher reports that a terminal is unavailable,
check that a terminal supported by that system integration is installed.

A terminal can open normally as an application yet not be recognized by your
desktop integration for other apps' `Terminal=true` requests. Resolution
depends on the installed desktop libraries and terminal integration. Searchd
does not guess custom command-line flags to work around that resolver.

## Managed shortcut

The shipped **Super+Space** binding opens the default interface. Starting the
shell leaves your active keymap in place. Check
`hyprctl binds` for conflicts and `hyprctl globalshortcuts` for
`hyprshelld:launcher`. If the chord is free and you maintain your own Lua
configuration, you can bind it in `hyprland.lua`.

```lua
hl.bind("SUPER + space", hl.dsp.global("hyprshelld:launcher"))
```

For configurations managed by HyprShelld, see
[Shortcuts and submaps](../keyboard-shortcuts.md) to change, disable, or reset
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
