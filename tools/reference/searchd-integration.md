# Searchd integration reference

This contributor reference describes boundaries relevant to changing Searchd's
catalog, activation, extraction, or shell integration. Normal use is documented
in the [Searchd user guide](../../docs/launcher.md).

## Ownership and request identity

`hyprshelld-searchd` owns one native application catalog, provider coordination,
and a private SQLite filesystem index. `hyprshelld-launcherd` owns both Full
launcher and Search bar presentation, focus, and output routing.
`hyprshelld-bard` owns the launcher button on each bar. Clicking it sends a
Quickshell IPC request to the running launcher instance with the clicked
output's name. Launcherd checks that the output still exists before toggling
the configured default mode there. Keyboard shortcuts go directly to launcherd
and use its focused-output routing. Config1 writes preferences, and Searchd
observes preferences and Favorites.

Applications, filesystem, Settings, and Web have independent bounded query and
action work. A slow browser or file-manager handler cannot consume application
launch capacity. Saturation is reported for the affected provider and capacity
returns when its work retires. Results and cancellation are generation-bound;
provider scores are not combined into a cross-provider ranking.

Settings search uses the checked authored
[route catalog](../../src/searchd/settings_route_catalog.cpp). Results carry
opaque capabilities rather than client-selected route IDs, QML filenames, or
commands. File Open/Show in folder similarly resolve short-lived caller-bound
capabilities and revalidate the configured-root policy. The public boundary
does not accept arbitrary file paths, shell commands, or URL templates.

See the [service](../../src/searchd/search_service.cpp),
[provider tests](../../tests/searchd_provider_dbus_test.cpp), and
[filesystem result resolver](../../src/searchd/filesystem_result_resolver.cpp).

## Application catalog and activation

The [GIO adapter](../../src/searchd/gio_application_adapter.cpp) uses
GDesktopAppInfo for Desktop Entry discovery, visibility, localization,
working directories, field codes, terminal handling, D-Bus activation, and
declared actions. It exposes typed catalog desktop IDs, optional declared
action IDs, and bounded optional Wayland activation tokens, not `Exec`, argv,
working directories, source paths, or native handles.

Application ranking uses deterministic exact, prefix, word-prefix, substring,
and bounded subsequence classes. QML consumes the order rather than re-ranking.
The catalog monitor retains the last complete snapshot during refresh or a
recoverable monitoring failure. Applications Retry refreshes that catalog.

Declared actions retain their localized names. Their icon field is empty:
GDesktopAppInfo supplies action IDs/names but no action-icon accessor. A second
action-group parser is not used to fill it.

Quickshell 0.3.1 does not supply a compositor-issued XDG activation token through
the current surface integration. The surface uses the empty optional-token
path. The native contract validates and preserves supplied nonempty tokens,
but this is not evidence that live shell launches have token-backed focus.

The adapter delegates `Terminal=true` resolution to GIO.
`qualifiesCurrentArchGhosttyAndKittyTerminalResolution` in the
[adapter tests](../../tests/searchd_gio_adapter_test.cpp) checks Ghostty's
supported `-e` behavior and argument/token preservation with fake executables.
Its Kitty-only rejection check is conditional on GLib 2.88, whose fallback
list omits Kitty. The earlier recorded Arch qualification used GLib 2.88.3,
Ghostty 1.3.1-2, and Kitty 0.48.2-1 without xdg-terminal-exec; it is not a
promise about later GLib resolution. Kitty's normal non-terminal desktop entry
is not affected. Requalify terminal behavior when supported dependencies change.

## Extraction isolation and index lifecycle

The [extraction process](../../src/searchd/extraction_process.cpp) gives
short-lived helpers an already-authorized file descriptor. Enabled parsers
share a two-second deadline including startup, 512 MiB address-space limit,
and 8 MiB protocol-output limit. Helpers cannot create network sockets or
child processes. Cancellation/expiry stops even native parser work; failed
partial results and native diagnostics are discarded. This is fault/resource
isolation, not a filesystem security sandbox.

The [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp)
withdraws newly disallowed results immediately and replaces the derived
generation. Safe broadening can retain committed results until promotion.
Rescan and Rebuild are distinct explicit requests using the same full
replacement primitive; completion comes from lifecycle state, not request
acceptance. Watch installation precedes the matching generation build;
incomplete coverage is reported as Changes may be delayed.

Disabling the master revokes traversal, watches, and results while retaining
the index. Confirmed deletion removes only the private database/WAL/SHM and
preserves settings and source files; it is not forensic erasure. Root health
is configuration-revision-bound, so changed folders cannot inherit older
per-root counts. Aggregate retained index evidence remains available when off.

The user guide retains exact extractable fields/types/bounds. Native authority
is [document extraction](../../src/searchd/document_extractor.h),
[media extraction](../../src/searchd/media_metadata_extractor.h),
[user attributes](../../src/searchd/user_xattr_extractor.h), and
[filesystem indexing](../../src/searchd/filesystem_name_index.h).

## Web and shortcut integration

The [Web provider](../../src/searchd/web_search_provider.cpp) has ten fixed
HTTPS endpoint descriptors and stable IDs from
[search_web_engines.h](../../src/config/search_web_engines.h). It normalizes
and percent-encodes a bounded query as one value and adds no affiliate or
browser-attribution parameters. Typing does not initiate network activity.
Only explicit activation invokes the default URI handler; no provider fallback
or arbitrary URL template exists.

The default managed shortcut ID is `hyprshelld.default.shell.launcher`; it emits
`hyprshelld:launcher` and participates in the same sparse default/override/
disable/reset layers as other managed shortcuts. The surface also registers
`hyprshelld:full-launcher` and `hyprshelld:search-bar`. Before opening a mode,
Settings checks for a unique shell registration and reads the active configuration
provider from `hyprctl -j status`. It dispatches a fixed `hl.dsp.global(...)`
expression on Lua or a fixed `global NAME` command on Hyprlang. Settings reports
acceptance only when Hyprland replies `ok`. Unrelated portal hotkeys may coexist
with the shell's registrations.
See the [surface controller](../../src/qml/HyprShelld/Client/searchd_surface_controller.cpp)
and [shortcut layers](hyprland-keybinding-layers.md).
