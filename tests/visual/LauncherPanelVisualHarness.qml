pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import HyprShelld.UI

ApplicationWindow {
    id: root

    property string sceneName: "browse"
    property string themeMode: "dark"
    property int launcherLayoutDirection: Qt.LeftToRight
    property bool edgeToEdgePanel: false
    property bool shellBorderEnabled: true
    property int shellBorderWidth: 1
    property bool fixtureReady: false
    property alias renderedItem: captureSurface
    property alias panelItem: launcherPanel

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
            hasActions: true
        },
        {
            desktopId: "org.gnome.Calendar.desktop",
            name: "Calendar",
            genericName: "Calendar",
            comment: "Manage events and appointments",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.gnome.Calculator.desktop",
            name: "Calculator",
            genericName: "Calculator",
            comment: "Perform calculations",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.libreoffice.LibreOffice.writer.desktop",
            name: "LibreOffice Writer",
            genericName: "Word Processor",
            comment: "Create and edit documents",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "com.mitchellh.ghostty.desktop",
            name: "Ghostty",
            genericName: "Terminal Emulator",
            comment: "Use the command line",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.kde.gwenview.desktop",
            name: "Gwenview",
            genericName: "Image Viewer",
            comment: "View and organize images",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.videolan.VLC.desktop",
            name: "VLC media player",
            genericName: "Media Player",
            comment: "Play video and audio",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.kde.discover.desktop",
            name: "Discover",
            genericName: "Software Center",
            comment: "Browse installed software",
            iconSource: "",
            hasActions: false
        }
    ]

    readonly property var filteredApplications: [
        applications[2],
        applications[5]
    ]

    readonly property var actions: [
        { actionId: "new-window", name: "New Window", iconSource: "" },
        { actionId: "private-window", name: "New Private Window", iconSource: "" },
        { actionId: "safe-mode", name: "Open in Safe Mode", iconSource: "" }
    ]

    width: 1120
    height: 760
    visible: true
    color: ShellTheme.colorFor(themeMode, "canvas")
    title: "HyprShelld Launcher visual fixture · " + sceneName

    Component.onCompleted: {
        ShellTheme.previewMode = themeMode;
        Qt.callLater(() => {
            root.fixtureReady = true;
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
        color: ShellTheme.canvas

        Rectangle {
            objectName: "launcherPanelHost"
            anchors.centerIn: parent
            width: root.edgeToEdgePanel
                ? parent.width : Math.min(parent.width - 32, 1060)
            height: root.edgeToEdgePanel
                ? parent.height : Math.min(parent.height - 32, 730)
            radius: root.edgeToEdgePanel ? 0 : 26
            color: ShellTheme.well
            border.width: 1
            border.color: ShellTheme.outline

            LauncherPanel {
                id: launcherPanel

                anchors.fill: parent
                categoryModel: root.categories
                applicationModel: root.sceneName === "empty"
                    || root.sceneName === "favorite-empty"
                    || root.sceneName === "category-empty"
                    || root.sceneName === "unavailable"
                    || root.sceneName === "initializing"
                    ? []
                    : root.sceneName === "filtered"
                        ? root.filteredApplications : root.applications
                actionModel: root.actions
                shellBorderEnabled: root.shellBorderEnabled
                shellBorderWidth: root.shellBorderWidth
                selectedCategoryId: root.sceneName === "favorite-empty"
                    ? "favorites"
                    : root.sceneName === "category-empty"
                        ? "utilities" : "all"
                selectedDesktopId: applicationModel.length > 0
                    ? String(applicationModel[0].desktopId) : ""
                selectedApplicationIndex: applicationModel.length > 0 ? 0 : -1
                filterText: root.sceneName === "filtered"
                    || root.sceneName === "querying" ? "write" : ""
                catalogStatus: root.sceneName === "initializing"
                    ? "initializing"
                    : root.sceneName === "unavailable"
                        ? "unavailable"
                        : root.sceneName === "degraded"
                            ? "degraded" : "ready"
                catalogErrorCode: root.sceneName === "unavailable"
                    ? "source-unavailable"
                    : root.sceneName === "degraded"
                        ? "monitor-unavailable" : ""
                queryPending: root.sceneName === "querying"
                queryErrorText: root.sceneName === "query-error"
                    ? "Filtering is temporarily unavailable." : ""
                actionsPending: root.sceneName === "actions-pending"
                actionErrorText: root.sceneName === "actions-error"
                    ? "Additional actions could not be loaded." : ""
                activationPendingDesktopId: root.sceneName === "activating"
                    ? selectedDesktopId : ""
                activationStatus: root.sceneName === "activation-error"
                    ? "launch-rejected" : ""
                animationsEnabled: false
                layoutDirection: root.launcherLayoutDirection
            }
        }
    }
}
