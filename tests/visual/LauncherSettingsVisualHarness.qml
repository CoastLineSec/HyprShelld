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

    width: 1120
    height: 820
    visible: true
    color: UI.ShellTheme.canvas
    title: "HyprShelld Launcher Settings visual fixture · " + sceneName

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
            catalogGeneration: root.sceneName === "offline" ? 0 : 12
            catalogErrorCode: root.sceneName === "offline"
                ? "source-unavailable" : root.sceneName === "degraded"
                    ? "monitor-unavailable" : "none"
            configAvailable: root.sceneName !== "readonly"
            active: true
            animationsEnabled: false
            layoutDirection: root.pageLayoutDirection
        }
    }
}
