pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import HyprShelld.UI as UI
import "../../src/settings" as Settings

Window {
    id: root

    property string sceneName: "ready"
    property string themeMode: "dark"
    property int pageLayoutDirection: Qt.LeftToRight
    property bool reducedMotion: true
    property bool fixtureReady: false
    property alias renderedItem: captureSurface
    property alias pageItem: launcherPage
    property var authorityFavorites: sceneName === "empty" ? [] : [
        "org.mozilla.firefox.desktop",
        "org.kde.dolphin.desktop",
        "org.example.Removed.desktop"
    ]

    readonly property var applications: [
        {
            desktopId: "org.mozilla.firefox.desktop",
            name: "Firefox",
            genericName: "Web Browser",
            comment: "Browse the web",
            iconSource: ""
        },
        {
            desktopId: "org.kde.dolphin.desktop",
            name: "Files",
            genericName: "File Manager",
            comment: "Browse files and folders",
            iconSource: ""
        },
        {
            desktopId: "org.kde.kate.desktop",
            name: "Kate",
            genericName: "Text Editor",
            comment: "Edit text and source code",
            iconSource: ""
        },
        {
            desktopId: "com.mitchellh.ghostty.desktop",
            name: "Ghostty",
            genericName: "Terminal Emulator",
            comment: "Use the command line",
            iconSource: ""
        },
        {
            desktopId: "org.gnome.Calendar.desktop",
            name: "Calendar",
            genericName: "Calendar",
            comment: "Manage appointments",
            iconSource: ""
        },
        {
            desktopId: "org.libreoffice.LibreOffice.writer.desktop",
            name: "LibreOffice Writer",
            genericName: "Word Processor",
            comment: "Create documents",
            iconSource: ""
        }
    ]
    readonly property bool filesystemScene:
        sceneName === "files" || sceneName.startsWith("files-")
    readonly property bool filesystemAdvancedScene:
        sceneName.startsWith("files-indexing")
    readonly property string filesystemLifecycleStatus: {
        if (!filesystemScene || sceneName === "files"
                || sceneName === "files-ready"
                || sceneName === "files-delete-confirm"
                || filesystemAdvancedScene) {
            return filesystemScene ? "ready" : "off";
        }
        return sceneName.slice(6);
    }
    readonly property bool filesystemHasBuiltMetrics:
        filesystemScene
        && !["needs-folders", "building", "unavailable"].includes(
            filesystemLifecycleStatus
        )

    width: 1120
    height: 820
    visible: true
    color: UI.ShellTheme.canvas
    title: "HyprShelld Searchd Settings visual fixture · " + sceneName

    // Match the real Settings window palette so Qt Quick Controls and shared
    // Settings rows are judged against the same dark/light semantic roles.
    palette.window: UI.ShellTheme.canvas
    palette.windowText: UI.ShellTheme.onSurface
    palette.base: UI.ShellTheme.card
    palette.alternateBase: UI.ShellTheme.floating
    palette.text: UI.ShellTheme.onSurface
    palette.brightText: UI.ShellTheme.onSurface
    palette.button: UI.ShellTheme.floating
    palette.buttonText: UI.ShellTheme.onSurface
    palette.highlight: UI.ShellTheme.primary
    palette.highlightedText: UI.ShellTheme.primaryForeground
    palette.placeholderText: UI.ShellTheme.onSurfaceMuted
    palette.light: UI.ShellTheme.floating
    palette.midlight: UI.ShellTheme.track
    palette.mid: UI.ShellTheme.outline
    palette.dark: UI.ShellTheme.outlineStrong
    palette.shadow: UI.ShellTheme.shadow
    palette.link: UI.ShellTheme.primary
    palette.linkVisited: UI.ShellTheme.primary
    palette.toolTipBase: UI.ShellTheme.floating
    palette.toolTipText: UI.ShellTheme.onSurface
    palette.disabled.window: UI.ShellTheme.canvas
    palette.disabled.windowText: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.base: UI.ShellTheme.card
    palette.disabled.alternateBase: UI.ShellTheme.floating
    palette.disabled.text: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.brightText: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.button: UI.ShellTheme.floating
    palette.disabled.buttonText: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.highlight: UI.ShellTheme.track
    palette.disabled.highlightedText: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.placeholderText: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.light: UI.ShellTheme.floating
    palette.disabled.midlight: UI.ShellTheme.track
    palette.disabled.mid: UI.ShellTheme.outline
    palette.disabled.dark: UI.ShellTheme.outlineStrong
    palette.disabled.shadow: UI.ShellTheme.shadow
    palette.disabled.link: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.linkVisited: UI.ShellTheme.onSurfaceDisabled
    palette.disabled.toolTipBase: UI.ShellTheme.floating
    palette.disabled.toolTipText: UI.ShellTheme.onSurfaceDisabled

    Component.onCompleted: {
        UI.ShellTheme.previewMode = themeMode;
        Qt.callLater(() => {
            if (sceneName === "conflict") {
                launcherPage.chooseApplication(
                    "org.kde.kate.desktop"
                );
                root.authorityFavorites = [
                    "com.mitchellh.ghostty.desktop"
                ];
            }
            if (sceneName === "files-delete-confirm") {
                const lifecycle = root.findByObjectName(
                    launcherPage, "searchdFilesystemLifecycleCard"
                );
                if (lifecycle)
                    lifecycle.requestDeleteConfirmation();
            }
            Qt.callLater(() => {
                if (filesystemAdvancedScene) {
                    const scroll = root.findByObjectName(
                        launcherPage, "searchdSettingsScroll"
                    );
                    const card = root.findByObjectName(
                        launcherPage,
                        sceneName.includes("metadata")
                            ? "searchdFilesystemMetadataCard"
                            : "searchdFilesystemContentPrivacyCard"
                    );
                    if (scroll && card) {
                        const position = card.mapToItem(
                            scroll.contentItem, 0, 0
                        );
                        scroll.contentItem.contentY = Math.max(0,
                            Math.min(
                                scroll.contentItem.contentHeight
                                    - scroll.contentItem.height,
                                position.y - 18
                            )
                        );
                    }
                }
                Qt.callLater(() => root.fixtureReady = true);
            });
        });
    }

    function findByObjectName(node, name) {
        if (!node)
            return null;
        if (node.objectName === name)
            return node;
        const children = node.children || [];
        for (const child of children) {
            const found = findByObjectName(child, name);
            if (found)
                return found;
        }
        return null;
    }

    Rectangle {
        id: captureSurface

        anchors.fill: parent
        color: UI.ShellTheme.canvas

        Settings.LauncherSettingsPage {
            id: launcherPage

            anchors.fill: parent
            favoriteDesktopIds: root.authorityFavorites
            applicationModel: root.sceneName === "offline"
                ? [] : root.applications
            catalogStatus: root.sceneName === "offline"
                ? "unavailable" : root.sceneName === "degraded"
                    ? "degraded" : "ready"
            shellBorderEnabled: true
            shellBorderWidth: root.sceneName === "degraded" ? 5 : 1
            searchDefaultSurfaceMode: root.sceneName === "experience"
                ? "search-bar" : "full-launcher"
            searchApplicationResultsEnabled: true
            searchWebResultsEnabled: true
            searchWebEngine: root.sceneName === "web"
                ? "brave" : "duckduckgo"
            searchFilesystemEnabled: root.filesystemScene
                && root.filesystemLifecycleStatus !== "off"
                && root.filesystemLifecycleStatus !== "needs-folders"
            searchFilesystemRoots: root.filesystemScene
                    && root.filesystemLifecycleStatus !== "needs-folders" ? [
                {
                    path: "/home/alex/Documents",
                    excludedRelativePathPrefixes: ["private", ".archive"]
                },
                {
                    path: "/home/alex/Projects",
                    excludedRelativePathPrefixes: [".git", "build"]
                }
            ] : []
            searchFilesystemIncludeHidden: root.filesystemScene
            searchFilesystemFollowSymlinks: false
            searchFilesystemIncludeNestedMounts: false
            searchFilesystemAllowRemoteFilesystems: false
            searchFilesystemSearchTextAndMarkupContents:
                root.filesystemAdvancedScene
            searchFilesystemSearchSourceCodeContents: false
            searchFilesystemSearchDocumentContents:
                root.filesystemAdvancedScene
            searchFilesystemSearchDocumentProperties:
                root.filesystemAdvancedScene
            searchFilesystemSearchMediaMetadata:
                root.filesystemAdvancedScene
            searchFilesystemSearchEmbeddedGpsLocation:
                root.filesystemAdvancedScene
            searchFilesystemSearchUserExtendedAttributes:
                root.filesystemAdvancedScene
            searchFilesystemMaximumExtractedInputSizeMiB:
                root.filesystemAdvancedScene ? 10 : 5
            searchFilesystemShowMatchedExcerpts:
                root.filesystemAdvancedScene
            searchFilesystemStatus: root.filesystemLifecycleStatus
            searchFilesystemErrorCode:
                root.filesystemLifecycleStatus === "failed"
                    ? "database-failure"
                    : root.filesystemLifecycleStatus === "partial"
                        ? "resource-limit-reached" : "none"
            searchFilesystemConfigRevision:
                root.filesystemScene ? 27 : 0
            searchConfigurationRevisionToken:
                root.filesystemScene ? "27" : "0"
            searchFilesystemGeneration:
                ["ready", "changes-delayed", "partial"].includes(
                    root.filesystemLifecycleStatus
                ) ? 14 : 0
            searchFilesystemIndexedFiles:
                root.filesystemHasBuiltMetrics ? 18432 : 0
            searchFilesystemIndexedFolders:
                root.filesystemHasBuiltMetrics ? 1268 : 0
            searchFilesystemIndexedContentFiles:
                root.filesystemAdvancedScene ? 7421 : 0
            searchFilesystemIndexedMetadataFiles:
                root.filesystemAdvancedScene ? 3814 : 0
            searchFilesystemIndexSizeBytes:
                root.filesystemHasBuiltMetrics ? 35651584 : 0
            searchFilesystemLastSuccessMilliseconds:
                root.filesystemHasBuiltMetrics ? 1788575400000 : -1
            searchFilesystemSkippedCounts:
                root.filesystemLifecycleStatus === "partial" ? [
                    {code: "hidden-entries", count: 124},
                    {code: "symbolic-links", count: 18},
                    {code: "mount-boundaries", count: 3},
                    {code: "access-failures", count: 6}
                ] : []
            searchFilesystemRootHealth:
                root.filesystemScene && root.filesystemHasBuiltMetrics ? [
                    {
                        configuredRootIndex: 0,
                        status: "ready",
                        indexedFiles: 11204,
                        indexedFolders: 842,
                        watchedDirectories: 842
                    },
                    {
                        configuredRootIndex: 1,
                        status: root.filesystemLifecycleStatus === "partial"
                            ? "watch-unavailable" : "ready",
                        indexedFiles: 7228,
                        indexedFolders: 426,
                        watchedDirectories:
                            root.filesystemLifecycleStatus === "partial"
                                ? 0 : 426
                    }
                ] : []
            searchFilesystemResultsEnabled:
                ["ready", "changes-delayed", "partial"]
                    .includes(root.filesystemLifecycleStatus)
            catalogGeneration: root.sceneName === "offline" ? 0 : 12
            catalogErrorCode: root.sceneName === "offline"
                ? "source-unavailable" : root.sceneName === "degraded"
                    ? "monitor-unavailable" : "none"
            configAvailable: root.sceneName !== "readonly"
            surfaceOpenAvailable: root.sceneName === "experience"
                || root.sceneName === "experience-full"
            active: true
            animationsEnabled: !root.reducedMotion
            layoutDirection: root.pageLayoutDirection
            currentSection: root.sceneName === "experience"
                    || root.sceneName === "experience-full"
                ? "experience" : root.filesystemScene
                    ? "files" : root.sceneName === "web"
                        ? "web" : "applications"
        }
    }
}
