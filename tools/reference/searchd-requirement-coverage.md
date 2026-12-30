# Searchd requirement coverage

This matrix traces the Searchd version-one product contract to its source,
Settings, public interfaces, documentation, and automated tests. It distinguishes
implemented behavior from intentionally excluded behavior and from checks that
require a separately authorized live Hyprland session.

A row marked **Implemented** has source and focused automated evidence. It does
not by itself mean that the corresponding live compositor interaction has been
accepted. A row marked **Pending live authorization** has an implemented
automated path but still needs a fresh real-session check. A row marked
**Intentionally unsupported or deferred** is outside the version-one contract
for the reason shown.

## Completion summary

| Gate | Status | Evidence |
| --- | --- | --- |
| One native Searchd service and one Search1 contract | **Implemented** | [Searchd service](../../src/searchd), [Search1 interface](../../interfaces/dbus/org.hyprshelld.Search1.xml), [Search1 contract test](../../tests/search1_contract_test.cpp), and [production-process test](../../tests/searchd_process_test.cpp) |
| Full launcher and compact Search bar contracts | **Implemented** | [surface implementation](../../src/launcherd/LauncherSurface.qml), [surface interaction tests](../../tests/qml/tst_search_surfaces.qml), and [controller tests](../../tests/searchd_controller_test.cpp) |
| Searchd Settings, persistence, validation, reset, and maintenance | **Implemented** | [Searchd Settings page](../../src/settings/LauncherSettingsPage.qml), [filesystem Settings](../../src/settings/SearchdFilesystemSettings.qml), [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), [configuration store tests](../../tests/config_store_test.cpp), and [Config1 D-Bus tests](../../tests/configd_dbus_test.cpp) |
| Filesystem traversal, index, extractors, lifecycle, and privacy | **Implemented** | Traversal, policy, persistence, and lifecycle are covered by [index tests](../../tests/searchd_filesystem_index_test.cpp) and [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp). Native parsing runs in descriptor-only supervised helpers; [process tests](../../tests/searchd_extraction_process_test.cpp) verify parent deadlines, memory/output limits, crash isolation, and healthy queries after failure. |
| Closed Web manifest and explicit-only browser activation | **Implemented** | [Web provider](../../src/searchd/web_search_provider.cpp), [engine manifest](../../src/config/search_web_engines.h), [Web tests](../../tests/searchd_web_search_provider_test.cpp), and [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Registered synthetic visual matrix | **Implemented** | Four passing CTests cover 81 QML cases per scale; see [Searchd visual qualification](launcher-visual-qualification.md) |
| Application, filesystem-query, and service-idle performance | **Implemented** | All three recorded gates pass; see [Searchd performance qualification](launcher-performance-qualification.md) |
| Initial unified Searchd automated baseline | **Recorded baseline** | 117/117 CTests passed on 2026-09-05 with the former coordinator-dbus wrapper excluded. Its binary passed 8/8 assertions separately on an activation-disabled private bus. This predates the subsequent correctness corrections and is not a fresh full-suite run of the current tree. |
| Focused correctness regression validation | **Recorded baseline** | The earlier correction pass ran 19/19 targeted CTests plus the complete qml-modules CTest: 20 unique suites, including the isolated coordinator wrapper, filesystem target privacy, renderer/schedule tests, and four Searchd visual matrices. The subsequent native-extraction isolation adds its own process regression suite; live acceptance remains separate. |
| Launcher/Searchd commit-snapshot validation | **Passed, 2026-09-05** | A fresh build and UI/Settings lint passed for the isolated Searchd commit snapshot. Its 41/41 targeted CTests passed, including all 471 QML cases, Search1, service/controller/provider/index/extractor regressions, Config1 persistence, coordinator checks, smoke, and staged installation. Synthetic actions and temporary roots were used; visual/performance baseline measurements were not rerun. |
| Initial unified Searchd live development check | **Accepted, 2026-09-05** | The running unified build passed its initial human check; both production modes rendered and Search1 was ready. Filesystem indexing remained off, and the missing unmanaged-session Super+Space binding was accepted for development. See [Searchd visual qualification](launcher-visual-qualification.md). |
| Extended live focus, output, filesystem, and real-action acceptance | **Deferred** | The initial check does not replace the full matrix in [Searchd visual qualification](launcher-visual-qualification.md). Extended file-search testing was deliberately deferred; these are not passed release gates. |

## Architecture, ownership, and migration

| Requirement | Status | Implementation and automated evidence |
| --- | --- | --- |
| Searchd is one product backed by one native hyprshelld-searchd process. | **Implemented** | [main.cpp](../../src/searchd/main.cpp), [searchd service unit](../../data/systemd/hyprshelld-searchd.service.in), [shell lifetime](../../docs/managing.md#stop-the-shell), and [production-process test](../../tests/searchd_process_test.cpp) |
| Full launcher and Search bar share Search1 and one surface/focus/output router. | **Implemented** | [LauncherSurfaceRouter.qml](../../src/launcherd/LauncherSurfaceRouter.qml), [shell globals](../../src/launcherd/shell.qml), and [router tests](../../tests/qml/tst_launcher_surface_router.qml) |
| One GIO application catalog, ranker, Favorites projection, and typed activation serve both modes. | **Implemented** | [launcher core](../../src/searchd/launcher_core.cpp), [GIO adapter](../../src/searchd/gio_application_adapter.cpp), [core tests](../../tests/searchd_core_test.cpp), and [GIO adapter tests](../../tests/searchd_gio_adapter_test.cpp) |
| Application, filesystem, Settings, and Web providers retain independent quotas, workers, cancellation, and health. | **Implemented** | [search service](../../src/searchd/search_service.cpp) and [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp), including blocked-provider query and action isolation, independent cancellation retirement, and per-provider action quota recovery |
| Filesystem or extractor failure does not invalidate the application catalog or application activation. | **Implemented** | Provider workers and the [supervised internal extractor](../../src/searchd/extraction_process.cpp) keep native crashes, timeouts, and resource failures outside Searchd. [Extraction process tests](../../tests/searchd_extraction_process_test.cpp) cover malicious compressed PDF input, worker faults, and healthy indexing/query after failure; [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) and [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) cover independent provider state. |
| No Launchd process, public Launcher1 interface, activation file, or target dependency remains after installation. | **Implemented** | [obsolete-artifact removal script](../../data/remove_obsolete_artifacts.cmake.in), [staged-install verification](../../tests/verify_staged_install.cmake), [unit contract test](../../tests/systemd_unit_contract_test.cpp), and [Search1 contract test](../../tests/search1_contract_test.cpp) |
| Existing Favorites, launcher placement, component identity, and ordinary launcher preference survive the service migration. | **Implemented** | [configuration store](../../src/configd/config_store.cpp), [component manifest](../../data/components/io.github.coastlinesec.hyprshelld.launcher/manifest.json), [configuration store tests](../../tests/config_store_test.cpp), and [component contract test](../../tests/component_contract_test.cpp) |
| Searchd reads configuration but does not become a second settings writer. | **Implemented** | [Search settings observer](../../src/searchd/search_settings_observer.cpp), [Config1 interface](../../interfaces/dbus/org.hyprshelld.Config1.xml), and [observer tests](../../tests/searchd_settings_observer_test.cpp) |

## Visible surface contract

| Requirement | Status | Implementation and automated evidence |
| --- | --- | --- |
| Full launcher exposes exactly Applications, Files, Folders, Settings, and Web. | **Implemented** | [SearchSourcePicker.qml](../../src/qml/HyprShelld/UI/SearchSourcePicker.qml) and test fullSourcePickerIsClosedAndDeliberate in [surface tests](../../tests/qml/tst_search_surfaces.qml) |
| Applications is selected when Full launcher opens; there is no All-providers source. | **Implemented** | [LauncherPanel.qml](../../src/qml/HyprShelld/UI/LauncherPanel.qml) and the closed-source-picker and single-source tests in [surface tests](../../tests/qml/tst_search_surfaces.qml) |
| Every Full launcher query is restricted to the one visibly selected source. A source change clears the prior projection, preserves the visible query, and reissues it only for the newly selected source; supported blank browse remains source-scoped. | **Implemented** | test fullLauncherScopesOneSelectedSource in [surface tests](../../tests/qml/tst_search_surfaces.qml) and test fullQueriesOnlySelectedSourceAndBrowseScopesAcceptBlank in [controller tests](../../tests/searchd_controller_test.cpp) |
| Full Applications retains Favorites, fixed application categories, responsive grid, keyboard/pointer selection, declared actions, and structured failures. | **Implemented** | [LauncherPanel.qml](../../src/qml/HyprShelld/UI/LauncherPanel.qml), [launcher core tests](../../tests/searchd_core_test.cpp), [GIO adapter tests](../../tests/searchd_gio_adapter_test.cpp), and [surface tests](../../tests/qml/tst_search_surfaces.qml) |
| Category arrows preserve focus in LTR and RTL; Tab reaches the query. Result-list arrows and Home/End reach offscreen rows, and Enter cannot repeat a pending activation. | **Implemented** | [source picker](../../src/qml/HyprShelld/UI/SearchSourcePicker.qml), [result list](../../src/qml/HyprShelld/UI/SearchResultList.qml), and keyboard/offscreen/pending-action regressions in [surface tests](../../tests/qml/tst_search_surfaces.qml) |
| Query failures expose a working Retry in both modes. Applications Retry refreshes the catalog and reissues the current query without activating a result or disrupting another provider. | **Implemented** | [Searchd controller](../../src/qml/HyprShelld/Client/searchd_controller.cpp), real-pointer Retry cases in [surface tests](../../tests/qml/tst_search_surfaces.qml), and catalog-refresh/failure/recovery coverage in [controller tests](../../tests/searchd_controller_test.cpp) |
| Full Files and Folders are distinct kinds backed by the same committed filesystem generation. | **Implemented** | [Searchd controller](../../src/qml/HyprShelld/Client/searchd_controller.cpp), [Search1 interface](../../interfaces/dbus/org.hyprshelld.Search1.xml), [controller tests](../../tests/searchd_controller_test.cpp), and [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Full Settings searches a closed build-checked authored route catalog. | **Implemented** | [route catalog](../../src/searchd/settings_route_catalog.cpp), [Settings provider](../../src/searchd/settings_route_catalog.h), [catalog tests](../../tests/searchd_settings_route_catalog_test.cpp), [provider tests](../../tests/searchd_settings_provider_test.cpp), and [route-intent tests](../../tests/settings_route_intent_test.cpp) |
| Full Web shows one action for the configured engine and opens nothing while typing. | **Implemented** | [Web provider](../../src/searchd/web_search_provider.cpp), test typingNeverActivatesWebAndExplicitRowDoes in [surface tests](../../tests/qml/tst_search_surfaces.qml), and explicit activation coverage in [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Search bar automatically presents enabled sections in fixed Applications, Files, Folders, Web order. | **Implemented** | [SearchBarPanel.qml](../../src/qml/HyprShelld/UI/SearchBarPanel.qml), test compactOrderIsFixedAndWebIsOneFinalRow in [surface tests](../../tests/qml/tst_search_surfaces.qml), and test compactUsesOneConcurrentRequestAndSeparateOpaqueModels in [controller tests](../../tests/searchd_controller_test.cpp) |
| Settings results never appear in Search bar. | **Implemented** | [SearchBarPanel.qml](../../src/qml/HyprShelld/UI/SearchBarPanel.qml) and the fixed compact-order assertions in [surface tests](../../tests/qml/tst_search_surfaces.qml) |
| Provider-local scores remain within their section; unrelated provider scores are not blended. | **Implemented** | Separate [SearchResultModel](../../src/qml/HyprShelld/Client/search_result_model.cpp) instances and section-order/model assertions in [controller tests](../../tests/searchd_controller_test.cpp) |
| A new query cancels the prior request generation and late replies cannot replace newer results. | **Implemented** | [Searchd controller](../../src/qml/HyprShelld/Client/searchd_controller.cpp), test cancellationAndSerialsRejectLateReplies in [controller tests](../../tests/searchd_controller_test.cpp), and cancellation fan-out in [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Disabled, unavailable, or failed providers remain isolated and do not reorder or hide unrelated sections. | **Implemented** | test providerFailureStaysInItsSection in [surface tests](../../tests/qml/tst_search_surfaces.qml), application-toggle coverage in [controller tests](../../tests/searchd_controller_test.cpp), and blocked-provider coverage in [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Shared shell border wraps the content box and preserves internal padding as width grows. | **Implemented** | [LauncherSurface.qml](../../src/launcherd/LauncherSurface.qml), shared-border status in [LauncherSettingsPage.qml](../../src/settings/LauncherSettingsPage.qml), and border-geometry tests in [surface tests](../../tests/qml/tst_search_surfaces.qml) and [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| The configured default mode is used by the Launcher button and Super+Space. | **Implemented** | [surface router](../../src/launcherd/LauncherSurfaceRouter.qml), [default keybinding](../../src/hyprland/default_keybindings.cpp), [keybinding-layer guide](hyprland-keybinding-layers.md), and [router tests](../../tests/qml/tst_launcher_surface_router.qml) |
| Users can explicitly open either mode without changing the default. | **Implemented** | **Open Full launcher** and **Open Search bar** in [LauncherSettingsPage.qml](../../src/settings/LauncherSettingsPage.qml), fixed asynchronous and registration-preflighted dispatch in [searchd_surface_controller.cpp](../../src/qml/HyprShelld/Client/searchd_surface_controller.cpp), and [surface-controller tests](../../tests/searchd_surface_controller_test.cpp) |
| Both explicit modes are available as Hyprland global targets for custom shortcuts. | **Implemented** | [shell globals](../../src/launcherd/shell.qml) expose hyprshelld:full-launcher and hyprshelld:search-bar. The managed shortcut guide documents the existing expert global action rather than inventing a second product default; see [keybinding layers](hyprland-keybinding-layers.md). |
| Logical requested/focused/first-output selection, one-surface reuse, dismissal, and output-removal behavior are deterministic. | **Implemented** | [LauncherSurfaceRouter.qml](../../src/launcherd/LauncherSurfaceRouter.qml) and [router tests](../../tests/qml/tst_launcher_surface_router.qml) |
| Real layer-shell placement, focus, input regions, mixed-DPI routing, rotation, and output hotplug work in the current unified build. | **Pending live authorization** | The automated router and visual matrices pass, but offscreen tests cannot prove compositor behavior. See [Searchd visual qualification](launcher-visual-qualification.md). |

## Settings and configuration contract

| Requirement | Status | Implementation and automated evidence |
| --- | --- | --- |
| Searchd has authored Experience, Applications, Files & folders, and Web sections rather than one generic advanced page. | **Implemented** | [LauncherSettingsPage.qml](../../src/settings/LauncherSettingsPage.qml), [SearchdFilesystemSettings.qml](../../src/settings/SearchdFilesystemSettings.qml), and [Settings visual matrix](launcher-visual-qualification.md) |
| Default mode is Full launcher; application and Web results default on; DuckDuckGo is the default engine. | **Implemented** | [search settings defaults](../../src/config/search_settings.h), [Web engine manifest](../../src/config/search_web_engines.h), [configuration store tests](../../tests/config_store_test.cpp), and [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| The compact section order is fixed and has no user reorder control. | **Implemented** | [SearchBarPanel.qml](../../src/qml/HyprShelld/UI/SearchBarPanel.qml) and compact order coverage in [surface tests](../../tests/qml/tst_search_surfaces.qml) |
| Ordered application Favorites can be added, removed, reordered, replaced, reset, and preserved while an app is missing. | **Implemented** | [LauncherSettingsPage.qml](../../src/settings/LauncherSettingsPage.qml), [Favorites observer](../../src/searchd/application_favorites_observer.cpp), [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), and [Favorites observer tests](../../tests/searchd_favorites_observer_test.cpp) |
| File and folder search defaults off, requires at least one explicit readable root, and creates no implicit whole-home root. | **Implemented** | [search settings defaults](../../src/config/search_settings.h), [filesystem Settings](../../src/settings/SearchdFilesystemSettings.qml), tests disabledAndNoAcceptedRootCreateNoDatabase in [index tests](../../tests/searchd_filesystem_index_test.cpp), and defaultsOffDoNotTouchStorage in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Root exclusions and traversal choices are bounded, validated, and saved atomically. | **Implemented** | [search settings schema](../../src/config/search_settings.h), [Config1 interface](../../interfaces/dbus/org.hyprshelld.Config1.xml), [filesystem Settings](../../src/settings/SearchdFilesystemSettings.qml), [configuration store tests](../../tests/config_store_test.cpp), and [Config1 D-Bus tests](../../tests/configd_dbus_test.cpp) |
| Narrow-root, private-repository, hidden-data, nested-mount, remote-filesystem, and embedded-location risks are explained at the owning controls. | **Implemented** | Privacy copy and conditional GPS warning in [SearchdFilesystemSettings.qml](../../src/settings/SearchdFilesystemSettings.qml), privacy-copy assertions in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), and metadata/privacy captures in [Searchd visual qualification](launcher-visual-qualification.md) |
| Hidden entries, symlinks, nested mounts, remote filesystems, every extractor, GPS, xattrs, and excerpts all reset off. | **Implemented** | [search settings defaults](../../src/config/search_settings.h), test filesystemAdvancedDefaultsArePrivateAndDoNotWrite and reset coverage in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), and [configuration store tests](../../tests/config_store_test.cpp) |
| GPS requires media metadata and turns off with it; excerpts require at least one extracted source. | **Implemented** | [filesystem Settings](../../src/settings/SearchdFilesystemSettings.qml), tests filesystemGpsRequiresMediaAndTurnsOffWithIt and filesystemExcerptDependencyBlocksInvalidDraft in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), and Config1 validation in [configuration store tests](../../tests/config_store_test.cpp) |
| Extracted input choices are exactly 1, 5, 10, or 25 MiB, with 5 MiB as reset/default. | **Implemented** | [document extractor contract](../../src/searchd/document_extractor.h), [search settings defaults](../../src/config/search_settings.h), [extractor tests](../../tests/searchd_document_extractor_test.cpp), and [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Every file type, searchable field, and fixed extraction bound is visible beside the owning controls. | **Implemented** | [SearchdFilesystemSettings.qml](../../src/settings/SearchdFilesystemSettings.qml), test filesystemExtractorContractsAreVisibleAndExact in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), [launcher guide](../../docs/launcher.md), and the exact manifest below |
| Lifecycle, per-root health, aggregate counts, size, last success, bounded diagnostics, and maintenance actions are visible. | **Implemented** | [SearchdFilesystemStatusCard.qml](../../src/settings/SearchdFilesystemStatusCard.qml), lifecycle/diagnostic/root-health cases in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), and [controller tests](../../tests/searchd_controller_test.cpp) |
| Experience, Favorites, traversal, and extraction drafts retain errors and require explicit conflict resolution. | **Implemented** | [LauncherSettingsPage.qml](../../src/settings/LauncherSettingsPage.qml), [SearchdFilesystemSettings.qml](../../src/settings/SearchdFilesystemSettings.qml), and conflict/error cases in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Folder selection preserves exact valid names; root/exclusion validation matches persisted normalization, Unicode, duplicate and byte limits. | **Implemented** | Picker and validation regression cases in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Per-folder health is attributed only to the exact saved root configuration; off-state root changes do not relabel retained counts. | **Implemented** | Lossless configuration revision matching in [filesystem Settings](../../src/settings/SearchdFilesystemSettings.qml), [controller tests](../../tests/searchd_controller_test.cpp), [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml), and disabledRootChangesDoNotRelabelRetainedHealth in [runtime tests](../../tests/searchd_filesystem_runtime_watch_test.cpp) |
| Config1 exposes the complete typed experience tuple, ordered a(sas) root/exclusion tuple, and advanced indexing tuple with exact Qt D-Bus type annotation. | **Implemented** | [Config1 interface](../../interfaces/dbus/org.hyprshelld.Config1.xml), [D-Bus type definitions](../../src/config/search_settings.h), [Config1 D-Bus tests](../../tests/configd_dbus_test.cpp), and [Config client tests](../../tests/config_client_test.cpp) |
| Searchd Settings offers direct, stateful, bounded Open actions for both modes. It verifies that the matching launcher global is registered before dispatch and exposes busy, unavailable, timeout, and rejected states. | **Implemented** | [LauncherSettingsPage.qml](../../src/settings/LauncherSettingsPage.qml), [Main.qml](../../src/settings/Main.qml), [surface controller](../../src/qml/HyprShelld/Client/searchd_surface_controller.cpp), [surface-controller tests](../../tests/searchd_surface_controller_test.cpp), and exact discoverability routes in [route catalog tests](../../tests/searchd_settings_route_catalog_test.cpp) |

## Exact extractor manifest and visible bounds

All extension matching below is ASCII-case-insensitive. Unlisted types remain
name-only. The Settings copy and test are
[SearchdFilesystemSettings.qml](../../src/settings/SearchdFilesystemSettings.qml)
and test filesystemExtractorContractsAreVisibleAndExact in
[tst_launcher_settings_page.qml](../../tests/qml/tst_launcher_settings_page.qml).

| Source | Exact version-one manifest | Fixed bounds and dependencies | Status and extractor evidence |
| --- | --- | --- | --- |
| Baseline name index | Basename, root-relative parent path, file/folder kind, size, modification time, root identity, and active exclusion policy | Basename at most 4,096 UTF-8 bytes; relative parent at most 32,768 UTF-8 bytes | **Implemented** — [filesystem_name_index.h](../../src/searchd/filesystem_name_index.h) and test storesBaselineFieldsAndOperationalDerivativesOnly in [index tests](../../tests/searchd_filesystem_index_test.cpp) |
| Text and markup contents | .txt, .text, .md, .markdown, .csv, .tsv, .json, .xml, .html, .htm, .xhtml | Selected 1/5/10/25 MiB input limit; at most 1,048,576 extracted code units | **Implemented** — [document_extractor.cpp](../../src/searchd/document_extractor.cpp) and test textAndMarkupFamilies in [document extractor tests](../../tests/searchd_document_extractor_test.cpp) |
| Source-code contents | .c, .h, .cc, .cpp, .cxx, .hh, .hpp, .hxx, .m, .mm, .cs, .java, .kt, .kts, .swift, .go, .rs, .zig, .py, .pyw, .rb, .php, .pl, .pm, .lua, .js, .jsx, .mjs, .cjs, .ts, .tsx, .qml, .sh, .bash, .zsh, .fish, .ps1, .css, .scss, .sass, .less, .sql, .cmake, .dart, .ex, .exs, .erl, .hrl, .clj, .cljs, .scala, .r, .jl, .vim, .asm, .s, .v, .sv, .vhd, .vhdl | Selected input limit; at most 1,048,576 extracted code units | **Implemented** — [document_extractor.cpp](../../src/searchd/document_extractor.cpp) and test sourceCodeFamily in [document extractor tests](../../tests/searchd_document_extractor_test.cpp) |
| Document contents | .pdf, .odt, .ods, .odp, .docx, .xlsx, .pptx | Selected input limit; at most 1,048,576 extracted code units; at most 2,048 PDF pages; ZIP-based documents allow at most 8 MiB per entry, 32 MiB expanded, 4,096 total entries, and 512 relevant entries | **Implemented** — [document_extractor.h](../../src/searchd/document_extractor.h), document-family and resource-limit cases in [document extractor tests](../../tests/searchd_document_extractor_test.cpp) |
| Document properties | title, author, subject, keywords for the same seven document types | Each value at most 4,096 code units; independently enabled from document content | **Implemented** — [document_extractor.cpp](../../src/searchd/document_extractor.cpp) and PDF/ODF/OOXML metadata cases in [document extractor tests](../../tests/searchd_document_extractor_test.cpp) |
| Photo, music, and video metadata | Photo: .jpg, .jpeg, .tif, .tiff, .png, .webp. Audio: .mp3, .flac, .ogg, .oga, .opus, .m4a, .wav. Video: .mp4, .m4v, .mov, .mkv, .webm. Descriptive fields: title, subtitle, description, comment, creator, album-artist, album, composer, genre, date, copyright, keywords, camera-make, camera-model, lens. | Selected input limit; each media value at most 4,096 code units; descriptive aggregate at most 32,768 code units | **Implemented** — [media_metadata_extractor.cpp](../../src/searchd/media_metadata_extractor.cpp) and tests exactVersionedAllowlists, defaultsDependenciesAndBounds, and extractsPhotoMusicAndVideoMetadata in [media tests](../../tests/searchd_media_metadata_extractor_test.cpp) |
| Embedded photo location | location-name, city, state, country, gps-latitude, gps-longitude, gps-altitude, only for .jpg, .jpeg, .tif, .tiff, .png, .webp | Requires media metadata; each value at most 4,096 code units; location aggregate at most 32,768 code units | **Implemented** — [media_metadata_extractor.cpp](../../src/searchd/media_metadata_extractor.cpp), [media tests](../../tests/searchd_media_metadata_extractor_test.cpp), and the dependency case in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Textual user extended attributes | Valid textual user.* names and values only; system.*, security.*, trusted.*, binary, malformed, and non-text values are excluded | At most 64 attributes, 16 KiB name list, 255 bytes per name, 4 KiB per value, 64 KiB total values per file, and 65,536 flattened code units | **Implemented** — [user_xattr_extractor.h](../../src/searchd/user_xattr_extractor.h) and test extractsOnlyBoundedTextualUserNamespace in [xattr tests](../../tests/searchd_user_xattr_extractor_test.cpp) |
| Matched excerpts | Extracted fields only; basename and relative-parent matches do not invent content excerpts | Requires an extracted source; single-line control-free output at most 240 UTF-16 code units; excerpts and query text are not persisted | **Implemented** — [filesystem index](../../src/searchd/filesystem_name_index.cpp), match-field/excerpt projection in [Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml), [index tests](../../tests/searchd_filesystem_index_test.cpp), and [controller tests](../../tests/searchd_controller_test.cpp) |
| Shared extraction budget | Supervised helpers across every enabled extractor for one file | Shared two-second parent deadline including startup, cancellation, 512 MiB helper address space, 8 MiB response cap, and typed skipped/error accounting | **Implemented** — [supervisor](../../src/searchd/extraction_process.cpp), [deadline](../../src/searchd/extraction_deadline.h), and [adversarial process tests](../../tests/searchd_extraction_process_test.cpp). Native document and media fixture suites also execute through the helper. |

The Search1 filesystem result projection exposes exactly these match-field IDs:
basename, relative-parent, text-markup-content, source-code-content,
document-content, document-title, document-author, document-subject,
document-keywords, media-metadata, embedded-location, and
user-extended-attribute. The wire row includes bounded presentation text and an
opaque result capability, never an actionable path. See
[Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml),
[advanced indexing service tests](../../tests/searchd_advanced_indexing_service_test.cpp),
and test filesystemMatchFieldsAndExcerptsAreClosedPresentationData in
[controller tests](../../tests/searchd_controller_test.cpp).

## Filesystem lifecycle, privacy, and action boundary

| Requirement | Status | Implementation and automated evidence |
| --- | --- | --- |
| Every generation is bound to the exact root, exclusion, traversal, extraction, size, and excerpt policy digest. | **Implemented** | [filesystem_name_index.cpp](../../src/searchd/filesystem_name_index.cpp) and policy-drift/generation cases in [index tests](../../tests/searchd_filesystem_index_test.cpp) |
| A replacement is built beside the committed database, integrity-checked, and atomically promoted. | **Implemented** | [filesystem_name_index.cpp](../../src/searchd/filesystem_name_index.cpp), tests preservesStableIdentityAndAdvancesGenerations and promotionVetoKeepsTheCommittedDatabase in [index tests](../../tests/searchd_filesystem_index_test.cpp) |
| Rescan and Rebuild currently use the same safe full-replacement primitive but remain separate user intents. | **Implemented** | [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp), [Search1 lifecycle contract](../../interfaces/dbus/org.hyprshelld.Search1.xml), retained-generation cases in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp), and distinct-action cases in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Same-policy refresh and broadening keep the prior generation, query context and live capabilities until atomic promotion. A complete watch set stays active during preparation. A set limited by resources is released before preparing new watches so it does not consume their quota. Newly eligible results do not leak early. | **Implemented** | [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp), test lifecycleQueriesActionsPolicyAndExpiry and broadening/supersession cases in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Any tightening or mixed broadening/tightening withdraws the old generation and revokes capabilities immediately. | **Implemented** | [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp) and the 17-case restrictivePolicyChangesWithdrawImmediately table in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Failed safe replacement remains queryable at the prior committed generation and Retry can promote a later replacement. | **Implemented** | test failedReplacementRetainsCommittedQueryAndRetry in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Failed tightening remains nonqueryable but continues to report physical stored-index size so the separate Delete action cannot disappear. | **Implemented** | test failedTighteningRemainsNonqueryableButDeletable in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) and off/failed state handling in [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp) |
| Turning the master off stops traversal, watching, and results while retaining roots and clearly reported stored-index evidence. | **Implemented** | [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp), test disabledMasterReportsStoredIndexAfterServiceRestart in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp), and off-state/delete cases in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Confirmed Delete removes the database and its SQLite sidecars. Both Delete and startup after Search1 registration remove interrupted builds named `filesystem.sqlite3.new.<digits>` with optional `-wal`, `-shm` or `-journal`. Only directly contained, user-owned regular files qualify. Startup preserves the committed index even with indexing disabled. | **Implemented** | [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp), exact deletion cases in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp), and delete-confirmation coverage in [Settings visual qualification](launcher-visual-qualification.md) |
| Expected policy skips remain diagnostics without falsely demoting a completely indexed and watched root from Ready. Hidden or excluded entries, skipped symlinks and mount boundaries, special entries, unsupported or disabled extraction types, over-size or encrypted candidates, and invalid textual user attributes are expected omissions. Invalid names or attributes, access/depth/path/entry limits, changed files, extractor resource limits, failures, and timeouts make that root Partial; incomplete monitoring instead reports Changes may be delayed. | **Implemented** | The exact expected-versus-unexpected classifier and root-health merge are in [filesystem_name_index.cpp](../../src/searchd/filesystem_name_index.cpp) and [filesystem_index_runtime.cpp](../../src/searchd/filesystem_index_runtime.cpp). Policy-skip and failure cases are covered in [index tests](../../tests/searchd_filesystem_index_test.cpp); Ready/Partial/delayed lifecycle projection is covered in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp). |
| The runtime exposes Off, Needs folders, Building, Ready, Updating, Changes may be delayed, Partial, Failed, and Deleting plus bounded per-root health and counts. | **Implemented** | [Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml), [SearchdFilesystemStatusCard.qml](../../src/settings/SearchdFilesystemStatusCard.qml), [controller tests](../../tests/searchd_controller_test.cpp), and lifecycle state matrix in [Settings QML tests](../../tests/qml/tst_launcher_settings_page.qml) |
| Watch changes are debounced; a watch failure retains a usable generation and reports delayed changes rather than claiming Ready. | **Implemented** | [filesystem change monitor](../../src/searchd/filesystem_change_monitor.cpp), [watch tests](../../tests/searchd_filesystem_runtime_watch_test.cpp), [change-monitor tests](../../tests/searchd_filesystem_change_monitor_test.cpp), and retained-watch lifecycle in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Corrupt storage fails closed or is rebuilt without serving an unverified generation. | **Implemented** | test rebuildsACorruptGeneration in [index tests](../../tests/searchd_filesystem_index_test.cpp) and corruptIndexFailsClosedAndDeleteIsExact in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Cache directory and database modes are private and database creation does not follow a symlink. | **Implemented** | [filesystem runtime](../../src/searchd/filesystem_index_runtime.cpp), test enforcesPrivateDatabaseModes in [index tests](../../tests/searchd_filesystem_index_test.cpp), and privateDatabaseCreationNeverFollowsSymlinks in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp) |
| Traversal stays beneath accepted roots and enforces hidden, symlink, mount, remote-filesystem, exclusion, loop, depth, path, and entry bounds. | **Implemented** | [filesystem_name_index.cpp](../../src/searchd/filesystem_name_index.cpp) and adversarial traversal cases in [index tests](../../tests/searchd_filesystem_index_test.cpp) |
| Open and Show in Folder use caller/request/generation-bound capabilities, re-open and revalidate the configured root, and reject injected or replaced entries. | **Implemented** | [filesystem result resolver](../../src/searchd/filesystem_result_resolver.cpp), [Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml), resolver cases in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp), and owner/expiry cases in [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Queries, filenames, paths, metadata, excerpts, and Web text do not enter Qt logs or journals. | **Implemented** | [privacy logging test](../../tests/searchd_privacy_logging_test.cpp) and private presentation/capability assertions throughout [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Local crawl, extraction, indexing, scoring, and query execution perform no network access or telemetry. | **Implemented** | Descriptor-only extractor boundaries in [document_extractor.h](../../src/searchd/document_extractor.h), [media_metadata_extractor.h](../../src/searchd/media_metadata_extractor.h), and [user_xattr_extractor.h](../../src/searchd/user_xattr_extractor.h), plus fake local providers in their focused tests |

## Web provider matrix

| Stable ID | Display name | Fixed HTTPS endpoint | Status |
| --- | --- | --- | --- |
| duckduckgo | DuckDuckGo | https://duckduckgo.com/?q= | **Implemented; default** |
| google | Google | https://www.google.com/search?q= | **Implemented** |
| bing | Microsoft Bing | https://www.bing.com/search?q= | **Implemented** |
| brave | Brave Search | https://search.brave.com/search?q= | **Implemented** |
| startpage | Startpage | https://www.startpage.com/sp/search?q= | **Implemented** |
| ecosia | Ecosia | https://www.ecosia.org/search?q= | **Implemented** |
| yahoo | Yahoo | https://search.yahoo.com/search?p= | **Implemented** |
| qwant | Qwant | https://www.qwant.com/?q= | **Implemented** |
| kagi | Kagi | https://kagi.com/search?q= | **Implemented** |
| mojeek | Mojeek | https://www.mojeek.com/search?q= | **Implemented** |

The immutable descriptors live in
[web_search_provider.cpp](../../src/searchd/web_search_provider.cpp), while
[search_web_engines.h](../../src/config/search_web_engines.h) supplies the closed
configuration IDs. [Web provider tests](../../tests/searchd_web_search_provider_test.cpp)
lock the ten endpoints, DuckDuckGo default, one exact query parameter,
Unicode/space encoding, reserved-text containment, and injection rejection.
[Provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) verify that
typing has no side effect, activation runs off the service event thread, the
configured engine must match, and failure never selects another engine.

## Typed public boundary

| Requirement | Status | Implementation and automated evidence |
| --- | --- | --- |
| Search1 uses bounded request IDs, expected generations, closed provider/kind/match values, and bounded row counts. | **Implemented** | [Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml), [Search1 contract test](../../tests/search1_contract_test.cpp), and malformed-bound cases in [Searchd D-Bus tests](../../tests/searchd_dbus_test.cpp) and [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp) |
| Application rows never expose Exec, argv, working directory, Desktop Entry path, native GIO handles, or backend diagnostics. | **Implemented** | [Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml), [GIO adapter](../../src/searchd/gio_application_adapter.cpp), and safe-projection tests in [Searchd D-Bus tests](../../tests/searchd_dbus_test.cpp) |
| Filesystem and Settings results expose opaque short-lived capabilities rather than caller-supplied paths or routes. | **Implemented** | [Search1](../../interfaces/dbus/org.hyprshelld.Search1.xml), [filesystem resolver](../../src/searchd/filesystem_result_resolver.cpp), [Settings route catalog](../../src/searchd/settings_route_catalog.cpp), [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp), and [Settings provider tests](../../tests/searchd_settings_provider_test.cpp) |
| Application, declared desktop action, file Open/Reveal, Settings route, and Web activations remain typed and bounded with no shell execution. | **Implemented** | [search service](../../src/searchd/search_service.cpp), [GIO adapter tests](../../tests/searchd_gio_adapter_test.cpp), [advanced indexing service test](../../tests/searchd_advanced_indexing_service_test.cpp), [Settings provider tests](../../tests/searchd_settings_provider_test.cpp), and [Web tests](../../tests/searchd_web_search_provider_test.cpp) |
| Capabilities expire, bind to caller/request/generation, and are revoked on policy or service identity changes. | **Implemented** | Expiry and owner cases in [provider D-Bus tests](../../tests/searchd_provider_dbus_test.cpp), replacement/expiry cases in [provider runtime tests](../../tests/searchd_provider_runtime_test.cpp), and owner-loss reset cases in [controller tests](../../tests/searchd_controller_test.cpp) |
| Terminal=true application handling remains owned by the supported GIO implementation and fails closed when no supported terminal is available. | **Implemented with documented platform limit** | test qualifiesCurrentArchGhosttyAndKittyTerminalResolution in [GIO adapter tests](../../tests/searchd_gio_adapter_test.cpp) and [launcher guide](../../docs/launcher.md) |

## Intentional version-one limits

| Surface | Classification | Concrete reason |
| --- | --- | --- |
| Settings results in compact Search bar | **Intentionally unsupported** | Compact order is fixed to Applications, Files, Folders, Web. Settings requires deliberate selection in Full launcher. |
| All-providers search in Full launcher | **Intentionally unsupported** | Full launcher is a deliberate category-driven control panel; unrelated sources must not leak into the selected scope. |
| User-reorderable compact sections | **Intentionally unsupported** | The compact order is a stable product contract and provider scores are not comparable across sections. |
| Implicit whole-home indexing or automatically selected roots | **Intentionally unsupported** | Explicit readable-root consent and narrow scope are the privacy boundary. |
| Custom Web URL templates or a moving remote provider catalog | **Deferred** | The closed structured HTTPS manifest prevents template, origin, and parameter injection. |
| Live Web suggestions, network-on-type, DNS-on-type, or provider fallback | **Intentionally unsupported** | Web is one explicit activation row; typing remains local and a failure must not silently change engines. |
| Searchd-managed Kagi credentials | **Intentionally unsupported** | Authentication and subscription state remain in the user's default browser. |
| OCR | **Intentionally unsupported** | No OCR engine or scanned-image interpretation belongs to the bounded version-one extractor contract. |
| Recursive archive search | **Intentionally unsupported** | ODF and OOXML containers are parsed only as bounded document formats; Searchd does not recursively crawl archive payloads. |
| Macro, script, or embedded-object execution | **Intentionally unsupported** | Search indexes bounded data and never executes document content. |
| External XML fetch, cloud enrichment, telemetry, or remote metadata lookup | **Intentionally unsupported** | Extraction, indexing, scoring, and queries are local-only. |
| Query, launch, clipboard, or frecency history | **Intentionally unsupported** | Version one stores no behavioral history. |
| Clipboard search or command search | **Intentionally unsupported** | They are not Searchd result sources, and Searchd exposes no shell-command execution boundary. |
| Caller-provided Exec text, argv, file path, Settings route ID, native handle, or Web URL template | **Intentionally unsupported** | Public activation is restricted to typed catalog identities or opaque request-bound capabilities. |
| Forensic secure-erasure guarantee | **Intentionally unsupported** | Delete removes Searchd's exact database members but cannot guarantee physical erasure on SSDs or copy-on-write storage. |
| Incremental Rescan implementation | **Deferred** | Rescan already provides the safe user intent but currently uses the same fully atomic replacement primitive as Rebuild. This avoids an unqualified incremental mutation path. |
| A second Launchd service, catalog, or Searchd-to-Launchd hop | **Intentionally removed** | One Searchd process owns the shared application implementation and avoids duplicate catalogs, ranks, and failure domains. |

## Automated qualification versus live acceptance

The isolated Searchd commit-snapshot run on 2026-09-05 passed 41/41 targeted
CTests, including all 471 QML cases with no failed or skipped cases in that suite.
The full build, UI/Settings lint, smoke test, and staged-install verification
also passed. This run covers the completed keyboard and Retry workflows,
per-provider action isolation and quota recovery, exact Settings validation,
and configuration-aligned folder health. It uses temporary roots and synthetic
actions on private test buses; it does not install or launch the live shell.

The automated evidence and earlier qualification baselines are:

- Search1 ABI, application core/GIO/service/process behavior, Config1
  persistence, migration, provider isolation, filesystem traversal and
  lifecycle, all extractors, Web activation, privacy logging, controllers,
  Settings, surface interaction, routing, and staged installation have focused
  tests linked above.
- The recorded four-test visual baseline passed at normal and 1.25× scaling. Each
  scale covers 38 Full/Search bar cases and 43 Settings cases, including dark
  and light themes, LTR/RTL, reduced and enabled motion, wide/portrait/compact
  layouts, every Full source, the compact section order, every lifecycle state,
  exact extractor disclosures, and failure states. See
  [Searchd visual qualification](launcher-visual-qualification.md).
- Recorded release measurements passed the 10,000-application warm-query p95 gate, the
  25,000-file SQLite query p95 gate, and the 60-second private-bus service-idle
  CPU gate. See [Searchd performance qualification](launcher-performance-qualification.md).
- The earlier whole-repository baseline passed 117/117 CTests after excluding the
  pre-existing `coordinator-dbus` wrapper. The exact coordinator test binary
  separately passed 8/8 assertions on the repository's existing
  activation-disabled private bus. Its default CTest wrapper discovers and
  auto-starts installed Config1 and ComponentManager1 services, whose inherited
  output descriptors kept the wrapper alive until its 30-second timeout in that
  baseline run. Subsequent whole-repository validation must isolate that wrapper
  from installed service activation. The final 41-test snapshot run is focused validation, not
  a rerun of that entire baseline or the visual/performance measurements.

The following checks remain **Pending live authorization** for the current
unified Search1 implementation:

- open and dismiss both modes through their normal bar, default shortcut,
  explicit Settings actions, and explicit global shortcut targets;
- launch a real application and declared desktop action, open and reveal a real
  indexed file, open an authored Settings route, and activate every Web engine
  path without any action occurring during typing;
- verify keyboard and pointer focus, focus recovery, click-through, active
  output placement, and the current empty-XDG-activation-token path;
- verify multiple outputs, mixed per-output DPI, real rotation, output removal
  and return, focus changes, and hotplug; and
- inspect both modes and Searchd Settings in the live compositor across the
  representative visual and failure-state matrix.

The 2026-09-05 initial unified live check is accepted for development, with file
indexing still off and further filesystem testing deferred. It does not satisfy
every check above or constitute release acceptance. No live installation,
service start, compositor mutation, or action is performed by maintaining this
matrix.
