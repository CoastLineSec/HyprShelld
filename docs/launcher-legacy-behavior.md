# Launcher legacy behavior disposition

This contributor note records which launcher behaviors were retained, deferred,
or rejected while building the native HyprShelld launcher. `LegacyHyprGlassShell`
was the sole legacy reference. It supplied behavior and interaction evidence,
not source, process, storage, or ownership architecture.

Legacy paths below are relative to `LegacyHyprGlassShell/`; current paths are
relative to this repository. Launchd is intentionally browse-first and
applications-only. Search, Settings routes, files, and web results belong to a
separate future Searchd slice. There are currently no Searchd implementation
paths in this repository, so the deferred rows are not partial implementations.

## Include

These behaviors are part of the native Launchd implementation. The legacy
intent was rewritten behind typed C++/Qt and GIO boundaries.

| Behavior | Legacy evidence | Current evidence and disposition |
|---|---|---|
| One installed-application catalog | `quickshell/Services/AppSearchService.qml:15-35`, `:83-118`, `:378-388` | `src/launchd/gio_application_adapter.cpp:235-387` — retain a single catalog while using GIO for XDG precedence, localization, visibility, malformed-entry isolation, and declared actions. |
| Browse-first grid, filter, and categories | `quickshell/Modals/Magnifier/Controller.qml:568-640`; `quickshell/Services/AppSearchService.qml:479-565` | `src/launchd/application_category.cpp:15-78`; `src/qml/HyprShelld/UI/LauncherPanel.qml:283-324`, `:510-562` — retain the interaction with the fixed vocabulary All, Favorites, Development, Internet, Office, Graphics, Audio & Video, Games, System, Utilities, and Other. |
| Deterministic match classes and bounded top-K results | `quickshell/Modals/Magnifier/Scorer.js:101-177`; `core/internal/server/search/nameindex.go:181-241`, `:291-419` | `src/launchd/application_ranker.cpp:180-297`, `:326-390` — retain exact, prefix, word, substring, and bounded fuzzy intent with stable ties; legacy Levenshtein and frecency are not carried forward. |
| Identity-stable keyboard and pointer selection | `quickshell/Modals/Magnifier/Controller.qml:443-457`; `quickshell/Modals/Magnifier/LauncherContent.qml:144-270` | `src/qml/HyprShelld/Client/launcher_controller.cpp:438-470`; `src/qml/HyprShelld/UI/LauncherApplicationGrid.qml:194-280` — selection follows desktop identity across filtering and model changes. |
| Ordered Favorites, including missing-ID repair | `quickshell/Common/SessionData.qml:1019-1047`; `quickshell/Modals/Magnifier/Controller.qml:160-166`; `quickshell/Modals/Magnifier/ItemTransformers.js:26`, `:66`; `quickshell/Modals/Magnifier/LauncherContextMenu.qml:77`, `:106`, `:214-221` | `src/launchd/launcher_core.cpp:52-75`, `:235-252`; `src/launchd/launcher_favorites_observer.cpp:84-119`, `:194-273`; `src/settings/LauncherSettingsPage.qml:190-360`, `:641-645`, `:1049-1057`, `:1517-1522` — complete the legacy intent: preserve configured order and missing IDs for Settings repair while omitting missing applications from the live grid. |
| Declared Desktop Entry actions | `quickshell/Modals/Magnifier/ItemTransformers.js:5-40`; `quickshell/Modals/Magnifier/LauncherContextMenu.qml:128-163`, `:239-269` | `src/launchd/gio_application_adapter.cpp:323-350`, `:489-592`; `src/qml/HyprShelld/UI/LauncherPanel.qml:795-815` — expose only declared, typed GIO actions. |
| Generation ordering and visible failure states | `quickshell/Modals/Magnifier/Controller.qml:663-675`, `:758-775`; `quickshell/Services/FileSearchService.qml:139-149` | `src/qml/HyprShelld/Client/launcher_controller.cpp:490-529`, `:648-810`; `src/qml/HyprShelld/UI/LauncherPanel.qml:384-487`, `:671-869` — strengthen the intent with owner epochs, cancellation, stale-reply rejection, and explicit degraded, unavailable, retry, and activation-failure states. |
| Bar affordance and one responsive launcher surface | `quickshell/Modules/Bar/Widgets/Launcher/LauncherWidget.qml:6-45`; `quickshell/Modals/Magnifier/LauncherContent.qml:313-684` | `src/surfaced/components/LauncherButtonComponent.qml:6-31`; `src/surfaced/LauncherSurfaceRouter.qml:31-81`; `src/surfaced/LauncherSurface.qml:26-50`, `:74-120` — retain the entry point and responsive navigation while keeping one surfaced-owned focus and output router. |

## Defer to Searchd or a later bounded slice

These behaviors are intentionally absent from the current applications-only
Launchd slice. Their legacy evidence informs later work but does not imply that
Searchd exists today.

| Behavior | Legacy evidence | Disposition |
|---|---|---|
| Compact upper-center query bar | `quickshell/Modals/Magnifier/MagnifierModalBar.qml:113-132`; `quickshell/Modals/Magnifier/MagnifierBarContent.qml:17-45`, `:238-418` | Rebuild as the separate surfaced-owned Searchd interface, not as a second Launchd mode. |
| Authored Settings search and deep navigation | `quickshell/Services/SettingsSearchService.qml:21-64`, `:66-113`, `:213-349` | Add to Searchd only after stable authored route and anchor IDs exist. |
| Filename-only files and folders | `quickshell/Modals/Magnifier/Controller.qml:700-857`; `quickshell/Modals/Magnifier/ItemTransformers.js:174-220` | Add through Searchd's explicit opt-in private index and request-bound typed result IDs; never expose raw paths as UI actions. |
| Demand-aware indexing, cancellation, and watcher degradation | `quickshell/Services/FileSearchService.qml:30-151`; `core/internal/server/search/demand.go:17-75`; `core/internal/server/search/watcher.go:15-23`, `:52-140` | Retain the behavioral contract in a future native C++/Qt, SQLite, and descriptor-relative implementation. |
| Explicit web search activation | The complete legacy provider table at `quickshell/Services/AppSearchService.qml:206-223` contains only Settings and Clipboard providers; no DuckDuckGo, Google, or Web provider exists. | This is a new Searchd feature: create no request while typing, then open an encoded query only after explicit activation. DuckDuckGo is the default and Google is the closed alternative. |
| Alternate layouts, section collapse, file filters, and sorting | `quickshell/Modals/Magnifier/Controller.qml:241-273`; `quickshell/Modals/Magnifier/LauncherContent.qml:511-684`; `quickshell/Modals/Magnifier/LauncherTab.qml:563-713` | Reconsider after the core Launchd and Searchd experiences have live usability evidence. |
| Hidden-app and custom display metadata | `quickshell/Services/AppSearchService.qml:83-153`; `quickshell/Modals/Magnifier/LauncherContent.qml:51-90`, `:813-903`; `quickshell/Modals/Magnifier/LauncherTab.qml:1109-1320` | Defer until ownership and stable desktop identity are settled; safe name, icon, and comment overrides are separable from launch mutation. |

## Reject

The following mixed-provider, tracking, unsafe-action, metadata-indexing, and
duplicate-controller architecture will not return.

| Behavior or architecture | Legacy evidence | Reason |
|---|---|---|
| One all-in-one Magnifier mixing applications, Settings, files, clipboard, and commands | `quickshell/Modals/Magnifier/Controller.qml:160-203`, `:643-697`; `quickshell/Services/AppSearchService.qml:206-325` | Launchd and Searchd have separate responsibilities and failure domains. |
| User-defined provider triggers, visibility, and ordering | `quickshell/Modals/Magnifier/LauncherTab.qml:725-1051` | Searchd's first provider set and section order are closed and predictable. |
| Clipboard search and history | `quickshell/Modals/Magnifier/Controller.qml:912-935`, `:1377-1387`; `quickshell/Modals/Magnifier/ItemTransformers.js:122-171` | It is outside the accepted privacy boundary. |
| Query history, launch history, and frecency | `quickshell/Modals/Magnifier/Controller.qml:58-72`, `:205-224`, `:1355-1360`; `quickshell/Modals/Magnifier/Scorer.js:115-148`; `quickshell/Services/AppSearchService.qml:390-449` | Launchd uses deterministic text relevance and explicit Favorites without behavioral tracking. |
| Raw commands, launch wrappers, dGPU injection, raw paths, and guessed terminals | `quickshell/Modals/Magnifier/Controller.qml:1450-1513`; `quickshell/Modals/Magnifier/LauncherContextMenu.qml:148-153`; `quickshell/Modals/Magnifier/LauncherTab.qml:540-555`; `quickshell/Modals/Magnifier/ItemTransformers.js:174-220` | Activation remains typed and GIO-owned. No shell, arbitrary argv, raw-path action, heuristic executable lookup, or terminal guess crosses the UI boundary. The legacy Commands section at `quickshell/Modals/Magnifier/Controller.qml:197-201` also had no result producer. |
| Per-application environment and extra launch flags | `quickshell/Modals/Magnifier/LauncherContent.qml:51-90`, `:880-903`; `quickshell/Services/AppSearchService.qml:142-153` | Legacy collected and stored these fields but did not project them into activation. Restoring that partial, unsafe mutation path would violate the typed activation boundary. |
| File contents, snippets, EXIF/GPS, xattrs, and tags | `core/internal/server/search/types.go:32-73`, `:93-107`; `core/internal/server/search/contentindex.go:12-23` | Future file search is filename-only and locally private. |
| Go, bbolt, custom IPC, and duplicate QML controllers | `core/internal/server/search/store.go:15-25`, `:45-80`; `quickshell/Modals/Magnifier/LauncherContent.qml:105-127`; `quickshell/Modals/Magnifier/MagnifierBarContent.qml:189-204`; `quickshell/Modules/Popouts/AppDrawerPopout.qml:95-125` | HyprShelld uses native services, future SQLite indexing, typed D-Bus contracts, and one surfaced-owned router/controller boundary. |
