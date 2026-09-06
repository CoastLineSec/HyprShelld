pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import HyprShelld.UI

ApplicationWindow {
    id: root

    property string surfaceMode: "search-bar"
    property string sceneName: "results"
    property string themeMode: "dark"
    property int surfaceLayoutDirection: Qt.LeftToRight
    property bool edgeToEdgePanel: false
    property bool shellBorderEnabled: true
    property int shellBorderWidth: 1
    property bool reducedMotion: true
    property bool fixtureReady: false
    property alias renderedItem: captureSurface
    readonly property var panelItem: surfaceLoader.item

    readonly property var categories: [
        { categoryId: "all", name: "All", iconSource: "" },
        { categoryId: "favorites", name: "Favorites", iconSource: "" },
        { categoryId: "development", name: "Development", iconSource: "" },
        { categoryId: "internet", name: "Internet", iconSource: "" },
        { categoryId: "office", name: "Office", iconSource: "" },
        { categoryId: "graphics", name: "Graphics", iconSource: "" },
        { categoryId: "audio-video", name: "Audio & Video", iconSource: "" },
        { categoryId: "games", name: "Games", iconSource: "" },
        { categoryId: "system", name: "System", iconSource: "" },
        { categoryId: "utilities", name: "Utilities", iconSource: "" },
        { categoryId: "other", name: "Other", iconSource: "" }
    ]

    readonly property var applications: [
        {
            desktopId: "org.kde.dolphin.desktop",
            name: "Files",
            genericName: "File Manager",
            comment: "Browse files and folders",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.mozilla.firefox.desktop",
            name: "Firefox",
            genericName: "Web Browser",
            comment: "Browse the web",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.kde.kate.desktop",
            name: "Kate",
            genericName: "Text Editor",
            comment: "Edit text and source code",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.gnome.Calendar.desktop",
            name: "Calendar",
            genericName: "Calendar",
            comment: "Manage events and appointments",
            iconSource: "",
            hasActions: false
        }
    ]

    readonly property var applicationResults: [
        {
            resultId: "visual:application:0",
            resultKind: "application",
            title: "Kate",
            subtitle: "Text Editor",
            excerptText: "",
            iconSource: "",
            primaryActionId: "launch",
            primaryActionLabel: "Open",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Application"
        },
        {
            resultId: "visual:application:1",
            resultKind: "application",
            title: "HyprShelld Settings",
            subtitle: "Desktop preferences",
            excerptText: "",
            iconSource: "",
            primaryActionId: "launch",
            primaryActionLabel: "Open",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Application"
        }
    ]

    readonly property var fileResults: [
        {
            resultId: "visual:file:0",
            resultKind: "file",
            title: "Searchd design.md",
            subtitle: "Projects/HyprShelld/docs",
            excerptText: "…native providers, private capabilities, and explicit Web activation…",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open",
            secondaryActionId: "reveal",
            secondaryActionLabel: "Show in folder",
            badgeText: "Markdown"
        },
        {
            resultId: "visual:file:1",
            resultKind: "file",
            title: "Desktop shell roadmap.pdf",
            subtitle: "Documents/Planning",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open",
            secondaryActionId: "reveal",
            secondaryActionLabel: "Show in folder",
            badgeText: "PDF"
        }
    ]

    readonly property var folderResults: [
        {
            resultId: "visual:folder:0",
            resultKind: "folder",
            title: "HyprShelld",
            subtitle: "Projects",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open folder",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Folder"
        },
        {
            resultId: "visual:folder:1",
            resultKind: "folder",
            title: "Screenshots",
            subtitle: "Pictures",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open folder",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Folder"
        }
    ]

    readonly property var settingsResults: [
        {
            resultId: "visual:settings:0",
            resultKind: "settings",
            title: "Searchd",
            subtitle: "Experience, applications, files and Web",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open-settings",
            primaryActionLabel: "Open Settings",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Settings"
        },
        {
            resultId: "visual:settings:1",
            resultKind: "settings",
            title: "Appearance",
            subtitle: "Theme, windows and animation",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open-settings",
            primaryActionLabel: "Open Settings",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Settings"
        }
    ]

    readonly property var webResults: [
        {
            resultId: "visual:web:0",
            resultKind: "web",
            title: "Search DuckDuckGo for “HyprShelld”",
            subtitle: "Opens in the default browser",
            excerptText: "",
            iconSource: "",
            primaryActionId: "search-web",
            primaryActionLabel: "Search the web",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "DuckDuckGo"
        }
    ]

    width: surfaceMode === "full-launcher" ? 1120 : 760
    height: surfaceMode === "full-launcher" ? 760 : 540
    visible: true
    color: ShellTheme.colorFor(themeMode, "canvas")
    title: "HyprShelld Searchd visual fixture · " + sceneName

    Component.onCompleted: {
        ShellTheme.previewMode = themeMode;
        Qt.callLater(() => {
            root.fixtureReady = true;
        });
    }

    function fullSourceId() {
        switch (root.sceneName) {
        case "files": return "files";
        case "activation-failure": return "files";
        case "folders": return "folders";
        case "settings": return "settings";
        case "web": return "web";
        default: return "applications";
        }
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
        color: ShellTheme.canvas

        Rectangle {
            anchors.centerIn: parent
            width: root.edgeToEdgePanel
                ? parent.width : parent.width - 32
            height: root.edgeToEdgePanel
                ? parent.height : parent.height - 32
            radius: root.edgeToEdgePanel ? 0 : 26
            color: ShellTheme.well
            border.width: 1
            border.color: ShellTheme.outline

            Loader {
                id: surfaceLoader

                anchors.fill: parent
                sourceComponent: root.surfaceMode === "full-launcher"
                    ? fullLauncherComponent : searchBarComponent
            }
        }
    }

    Component {
        id: fullLauncherComponent

        LauncherPanel {
            categoryModel: root.categories
            applicationModel: root.applications
            actionModel: []
            fileModel: root.fileResults
            folderModel: root.folderResults
            settingsModel: root.settingsResults
            webModel: root.webResults
            shellBorderEnabled: root.shellBorderEnabled
            shellBorderWidth: root.shellBorderWidth
            selectedSourceId: root.fullSourceId()
            selectedCategoryId: "all"
            selectedDesktopId: String(root.applications[0].desktopId)
            selectedApplicationIndex: 0
            filterText: selectedSourceId === "applications" ? "" : "hypr"
            applicationResultsEnabled:
                root.sceneName !== "applications-disabled"
            catalogStatus: "ready"
            fileStatus: root.sceneName === "provider-failure"
                ? "failed" : "ready"
            folderStatus: "ready"
            settingsStatus: "ready"
            webStatus: "ready"
            fileErrorText: root.sceneName === "provider-failure"
                ? "The local file index is unavailable." : ""
            resultActivationErrorText:
                root.sceneName === "activation-failure"
                    ? "The selected file could not be opened." : ""
            animationsEnabled: !root.reducedMotion
            layoutDirection: root.surfaceLayoutDirection
        }
    }

    Component {
        id: searchBarComponent

        SearchBarPanel {
            applicationModel: root.applicationResults
            fileModel: root.sceneName === "provider-failure"
                ? [] : root.fileResults
            folderModel: root.folderResults
            webModel: root.webResults
            shellBorderEnabled: root.shellBorderEnabled
            shellBorderWidth: root.shellBorderWidth
            queryText: root.sceneName === "empty" ? "" : "hyprshelld"
            applicationResultsEnabled: true
            fileResultsEnabled: true
            folderResultsEnabled: true
            webResultsEnabled: true
            applicationStatus: "ready"
            fileStatus: root.sceneName === "provider-failure"
                ? "failed" : "ready"
            folderStatus: "ready"
            webStatus: "ready"
            fileErrorText: root.sceneName === "provider-failure"
                ? "The local file index is unavailable." : ""
            activationErrorText: root.sceneName === "activation-failure"
                ? "The selected result could not be opened." : ""
            animationsEnabled: !root.reducedMotion
            layoutDirection: root.surfaceLayoutDirection
        }
    }
}
