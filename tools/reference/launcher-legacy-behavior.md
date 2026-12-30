# Launcher legacy behavior disposition

This contributor note records which launcher and search behaviors were retained,
accepted for later implementation, or rejected while building native Searchd.
`LegacyHyprGlassShell` was the sole legacy reference. It supplied behavior and
interaction evidence, not source, process, storage, or ownership architecture.
No DMS implementation is used.

Legacy paths below are relative to `LegacyHyprGlassShell/`; current paths are
relative to this repository. Searchd now owns the one application catalog and
the one service boundary for both product modes. The compact Search bar and all
five deliberate Full-launcher sources are native HyprShelld implementations.

## Include

These behaviors are part of Searchd's native application implementation. The
legacy intent was rewritten behind typed C++/Qt and GIO boundaries.

| Behavior | Legacy evidence | Current evidence and disposition |
|---|---|---|
| One installed-application catalog | `quickshell/Services/AppSearchService.qml:15-35`, `:83-118`, `:378-388` | `src/searchd/gio_application_adapter.cpp:235-387` — retain a single catalog while using GIO for XDG precedence, localization, visibility, malformed-entry isolation, and declared actions. |
| Browse-first grid, filter, and application categories | `quickshell/Modals/Magnifier/Controller.qml:568-640`; `quickshell/Services/AppSearchService.qml:479-565` | `src/searchd/application_category.cpp:15-78`; `src/qml/HyprShelld/UI/LauncherPanel.qml:283-324`, `:510-562` — retain the interaction with the fixed vocabulary All, Favorites, Development, Internet, Office, Graphics, Audio & Video, Games, System, Utilities, and Other inside the Full launcher's Applications category. |
| Deterministic match classes and bounded top-K results | `quickshell/Modals/Magnifier/Scorer.js:101-177`; `core/internal/server/search/nameindex.go:181-241`, `:291-419` | `src/searchd/application_ranker.cpp:180-297`, `:326-390` — retain exact, prefix, word, substring, and bounded fuzzy intent with stable ties; legacy Levenshtein and frecency are not carried forward. |
| Identity-stable keyboard and pointer selection | `quickshell/Modals/Magnifier/Controller.qml:443-457`; `quickshell/Modals/Magnifier/LauncherContent.qml:144-270` | `src/qml/HyprShelld/Client/launcher_controller.cpp:438-470`; `src/qml/HyprShelld/UI/LauncherApplicationGrid.qml:194-280` — changed nonblank text selects the first match. Clearing the filter, changing category or refreshing the catalog preserves desktop identity when possible. A resting pointer never replaces the selection. |
| Ordered Favorites, including missing-ID repair | `quickshell/Common/SessionData.qml:1019-1047`; `quickshell/Modals/Magnifier/Controller.qml:160-166`; `quickshell/Modals/Magnifier/ItemTransformers.js:26`, `:66`; `quickshell/Modals/Magnifier/LauncherContextMenu.qml:77`, `:106`, `:214-221` | `src/searchd/launcher_core.cpp:52-75`, `:235-252`; `src/searchd/application_favorites_observer.cpp:84-119`, `:194-273`; `src/settings/LauncherSettingsPage.qml:190-360`, `:641-645`, `:1049-1057`, `:1517-1522` — preserve configured order and missing IDs for Settings repair while omitting missing applications from the live grid. |
| Declared Desktop Entry actions | `quickshell/Modals/Magnifier/ItemTransformers.js:5-40`; `quickshell/Modals/Magnifier/LauncherContextMenu.qml:128-163`, `:239-269` | `src/searchd/gio_application_adapter.cpp:323-350`, `:489-592`; `src/qml/HyprShelld/UI/LauncherPanel.qml:795-815` — expose only declared, typed GIO actions. |
| Generation ordering and visible failure states | `quickshell/Modals/Magnifier/Controller.qml:663-675`, `:758-775`; `quickshell/Services/FileSearchService.qml:139-149` | `src/qml/HyprShelld/Client/launcher_controller.cpp:490-529`, `:648-810`; `src/qml/HyprShelld/UI/LauncherPanel.qml:384-487`, `:671-869` — strengthen the intent with owner epochs, cancellation, stale-reply rejection, and explicit degraded, unavailable, retry, and activation-failure states. |
| Bar affordance and one responsive Full launcher surface | `quickshell/Modules/Bar/Widgets/Launcher/LauncherWidget.qml:6-45`; `quickshell/Modals/Magnifier/LauncherContent.qml:313-684` | `src/bard/components/LauncherButtonComponent.qml:6-31`; `src/launcherd/LauncherSurfaceRouter.qml:31-81`; `src/launcherd/LauncherSurface.qml:26-50`, `:74-120` — retain the entry point and responsive navigation while keeping one launcher focus and output router. |

## Searchd expansion

These retained product ideas were independently implemented behind Searchd's
native typed boundaries. The legacy project remains behavioral evidence only.

| Behavior | Legacy evidence | Accepted disposition |
|---|---|---|
| Compact upper-center Search bar | `quickshell/Modals/Magnifier/MagnifierModalBar.qml:113-132`; `quickshell/Modals/Magnifier/MagnifierBarContent.qml:17-45`, `:238-418` | Implemented as Searchd's second launcher-owned mode with separate Applications, Files, Folders, and Web sections in that fixed order and no Settings results. |
| Deliberate Full launcher source selection | `quickshell/Modals/Magnifier/LauncherTab.qml:563-713` | Implemented with top-level Applications, Files, Folders, Settings, and Web sources. Applications remains initial; a query reaches only the visibly selected source and there is no universal All-sources mode. |
| Authored Settings search and deep navigation | `quickshell/Services/SettingsSearchService.qml:21-64`, `:66-113`, `:213-349` | Implemented through a build-checked 62-entry catalog and caller-bound opaque result capabilities. The receiving Settings process accepts only exact authored route and anchor combinations. |
| Files and folders | `quickshell/Modals/Magnifier/Controller.qml:700-857`; `quickshell/Modals/Magnifier/ItemTransformers.js:174-220` | Implemented through Searchd's private local SQLite name index after informed opt-in and at least one selected root. Hidden entries, symlink traversal, nested mounts, and remote filesystems default off. |
| Optional content and metadata search | `core/internal/server/search/types.go:32-73`, `:93-107`; `core/internal/server/search/contentindex.go:12-23` | File contents, document properties, media and image metadata, embedded GPS, textual tags and extended attributes, and matched excerpts are separate controls that all default off. Each must land with exact supported fields and types plus extraction, persistence, query, purge/rebuild, failure, and test coverage. |
| Demand-aware indexing, cancellation, and watcher degradation | `quickshell/Services/FileSearchService.qml:30-151`; `core/internal/server/search/demand.go:17-75`; `core/internal/server/search/watcher.go:15-23`, `:52-140` | Retain the behavioral contract in Searchd's native C++/Qt, SQLite, and descriptor-relative implementation without carrying the legacy backend. |
| Explicit Web activation | The complete legacy provider table at `quickshell/Services/AppSearchService.qml:206-223` contains only Settings and Clipboard providers; no Web provider exists. | Implemented as one final explicit activation result that performs no network or browser action while typing. The fixed list is DuckDuckGo, Google, Microsoft Bing, Brave Search, Startpage, Ecosia, Yahoo, Qwant, Kagi, and Mojeek; DuckDuckGo is the default. |
| Alternate layouts, section collapse, file filters, and sorting | `quickshell/Modals/Magnifier/Controller.qml:241-273`; `quickshell/Modals/Magnifier/LauncherContent.qml:511-684`; `quickshell/Modals/Magnifier/LauncherTab.qml:563-713` | Reconsider only after the core Searchd modes have live usability evidence. |
| Hidden-app and custom display metadata | `quickshell/Services/AppSearchService.qml:83-153`; `quickshell/Modals/Magnifier/LauncherContent.qml:51-90`, `:813-903`; `quickshell/Modals/Magnifier/LauncherTab.qml:1109-1320` | Defer until ownership and stable desktop identity are settled; safe name, icon, and comment overrides are separable from launch mutation. |

## Reject

The following unscoped composition, tracking, unsafe-action, and duplicate-
controller architecture will not return.

| Behavior or architecture | Legacy evidence | Reason |
|---|---|---|
| One undifferentiated Magnifier mixing applications, Settings, files, clipboard, and commands | `quickshell/Modals/Magnifier/Controller.qml:160-203`, `:643-697`; `quickshell/Services/AppSearchService.qml:206-325` | The compact mode keeps fixed provider sections, while the Full launcher queries one deliberately selected category. Clipboard and command results remain excluded. |
| User-defined provider triggers, visibility, and ordering | `quickshell/Modals/Magnifier/LauncherTab.qml:725-1051` | Searchd's provider set, Full launcher categories, and compact section order are closed and predictable. |
| Clipboard search and history | `quickshell/Modals/Magnifier/Controller.qml:912-935`, `:1377-1387`; `quickshell/Modals/Magnifier/ItemTransformers.js:122-171` | It is outside the accepted privacy boundary. |
| Query history, launch history, and frecency | `quickshell/Modals/Magnifier/Controller.qml:58-72`, `:205-224`, `:1355-1360`; `quickshell/Modals/Magnifier/Scorer.js:115-148`; `quickshell/Services/AppSearchService.qml:390-449` | Searchd uses deterministic text relevance and explicit Favorites without behavioral tracking. |
| Raw commands, launch wrappers, dGPU injection, raw paths, and guessed terminals | `quickshell/Modals/Magnifier/Controller.qml:1450-1513`; `quickshell/Modals/Magnifier/LauncherContextMenu.qml:148-153`; `quickshell/Modals/Magnifier/LauncherTab.qml:540-555`; `quickshell/Modals/Magnifier/ItemTransformers.js:174-220` | Activation remains typed and GIO-owned. No shell, arbitrary argv, raw-path action, heuristic executable lookup, or terminal guess crosses the UI boundary. The legacy Commands section at `quickshell/Modals/Magnifier/Controller.qml:197-201` also had no result producer. |
| Per-application environment and extra launch flags | `quickshell/Modals/Magnifier/LauncherContent.qml:51-90`, `:880-903`; `quickshell/Services/AppSearchService.qml:142-153` | Legacy collected and stored these fields but did not project them into activation. Restoring that partial, unsafe mutation path would violate the typed activation boundary. |
| Go, bbolt, custom IPC, and duplicate QML controllers | `core/internal/server/search/store.go:15-25`, `:45-80`; `quickshell/Modals/Magnifier/LauncherContent.qml:105-127`; `quickshell/Modals/Magnifier/MagnifierBarContent.qml:189-204`; `quickshell/Modules/Popouts/AppDrawerPopout.qml:95-125` | HyprShelld uses one native C++/Qt Searchd service, a private SQLite derived index, typed D-Bus contracts, and launcher-owned focus and routing. |
