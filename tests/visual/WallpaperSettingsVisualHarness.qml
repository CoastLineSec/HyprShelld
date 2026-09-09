pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import HyprShelld.UI
import "../../src/settings" as Settings

Window {
    id: root
    width: 850
    height: 900
    color: ShellTheme.canvas
    property string themeMode: "dark"
    property int pageLayoutDirection: Qt.LeftToRight
    property alias page: page
    property alias fixtureConfig: config
    property alias fixtureRuntime: runtime
    property alias fixtureLibrary: library
    property bool dayReady: false
    property bool nightReady: false
    readonly property bool fixtureReady: dayReady && nightReady

    Rectangle {
        anchors.fill: parent
        color: ShellTheme.canvas
    }

    Canvas {
        id: illustration
        width: 640
        height: 400
        visible: false
        onPaint: {
            const context = getContext("2d");
            const sky = context.createLinearGradient(0, 0, 0, height);
            sky.addColorStop(0, "#20445d");
            sky.addColorStop(1, "#a8d5c1");
            context.fillStyle = sky;
            context.fillRect(0, 0, width, height);
            context.fillStyle = "#eadcc0";
            context.beginPath();
            context.arc(490, 96, 33, 0, Math.PI * 2);
            context.fill();
            context.fillStyle = "#4f8c96";
            context.beginPath();
            context.moveTo(0, 290);
            context.lineTo(210, 116);
            context.lineTo(420, 340);
            context.lineTo(0, 400);
            context.fill();
            context.fillStyle = "#2c6777";
            context.beginPath();
            context.moveTo(180, 400);
            context.lineTo(440, 170);
            context.lineTo(640, 330);
            context.lineTo(640, 400);
            context.fill();
            context.fillStyle = "#183f52";
            context.beginPath();
            context.moveTo(0, 360);
            context.quadraticCurveTo(210, 245, 640, 360);
            context.lineTo(640, 400);
            context.lineTo(0, 400);
            context.fill();
            root.dayReady = true;
        }
    }

    Canvas {
        id: nightIllustration
        width: 640
        height: 400
        visible: false
        onPaint: {
            const context = getContext("2d");
            const sky = context.createLinearGradient(0, 0, 0, height);
            sky.addColorStop(0, "#101b35");
            sky.addColorStop(1, "#596184");
            context.fillStyle = sky;
            context.fillRect(0, 0, width, height);
            context.fillStyle = "#e7e5ef";
            context.beginPath();
            context.arc(490, 96, 25, 0, Math.PI * 2);
            context.fill();
            for (const star of [[45, 44], [163, 72], [316, 39], [394, 119], [560, 41], [595, 135]])
                context.fillRect(star[0], star[1], 2, 2);
            context.fillStyle = "#38455d";
            context.beginPath();
            context.moveTo(0, 290);
            context.lineTo(210, 116);
            context.lineTo(420, 340);
            context.lineTo(0, 400);
            context.fill();
            context.fillStyle = "#283149";
            context.beginPath();
            context.moveTo(180, 400);
            context.lineTo(440, 170);
            context.lineTo(640, 330);
            context.lineTo(640, 400);
            context.fill();
            context.fillStyle = "#151f34";
            context.beginPath();
            context.moveTo(0, 360);
            context.quadraticCurveTo(210, 245, 640, 360);
            context.lineTo(640, 400);
            context.lineTo(0, 400);
            context.fill();
            root.nightReady = true;
        }
    }

    QtObject {
        id: config
        property bool available: true
        property bool wallpaperSupported: true
        property bool wallpaperRotationSupported: true
        property bool effectiveAppearanceSupported: true
        property string effectiveAppearanceMode: root.themeMode
        property bool busy: false
        property string revisionToken: "17"
        property string lastErrorOperation: ""
        property string lastErrorMessage: ""
        property var wallpaperSettings: ({
                enabled: true,
                default: {
                    path: "/Pictures/Wallpapers/coast.png",
                    fit: "cover"
                },
                outputs: {
                    "HDMI-A-1": {
                        path: "/Pictures/Wallpapers/portrait.jpg",
                        fit: "contain"
                    },
                    "DP-9": {
                        path: "/Pictures/Wallpapers/office.png",
                        fit: "tile"
                    }
                }
            })
        function setWallpaper(settings, revision) {
        }
        function resetWallpaper(revision) {
        }
    }
    QtObject {
        id: runtime
        property bool available: true
        property bool busy: false
        property string status: "ready"
        property string message: "Saved wallpaper requests were accepted by hyprpaper."
        property string transitionMessage: ""
        property string builtInLightPath: ""
        property string builtInDarkPath: ""
        property bool rotationSupported: true
        property string revisionToken: "17"
        property var rotations: []
        property var displays: [
            {
                name: "DP-1",
                description: "Landscape · 1920 × 1080",
                width: 1920,
                height: 1080
            },
            {
                name: "HDMI-A-1",
                description: "Portrait · 1080 × 1920",
                width: 1080,
                height: 1920
            }
        ]
        property var outputs: [
            {
                name: "DP-1",
                path: "/Pictures/Wallpapers/coast.png",
                reportedPath: "/Pictures/Wallpapers/coast.png",
                fit: "cover",
                status: "accepted",
                message: ""
            }
        ]
        property int token: 0
        signal validationFinished(int token, string path, bool valid, string message)
        function validateImage(path) {
            const current = ++token;
            Qt.callLater(() => validationFinished(current, path, true, ""));
            return current;
        }
        function previewUrl(path) {
            if (path.length > 0 && path === builtInLightPath)
                return Qt.resolvedUrl("../../data/wallpaper/backgrounds/quiet-peaks-light.png");
            if (path.length > 0 && path === builtInDarkPath)
                return Qt.resolvedUrl("../../data/wallpaper/backgrounds/quiet-peaks-dark.png");
            return path.includes("night") ? nightIllustration.toDataURL("image/png") : illustration.toDataURL("image/png");
        }
        function localFilePath(url) {
            return "";
        }
        function retry() {
        }
        function refreshDisplays() {
        }
        function stepRotation(name, direction, revision) {
        }
    }
    QtObject {
        id: library
        property bool active: false
        property string folder: ""
        property var entries: []
        property bool busy: false
        property string errorMessage: ""
        property string notice: ""
        property int page: 0
        property int pageCount: 0
        property int totalCount: 0
        property string generationToken: "1"
        function refresh() {
        }
        function previousPage() {
            --library.page;
        }
        function nextPage() {
            ++library.page;
        }
        function localFolderPath(url) {
            return url.toString().substring(7);
        }
    }
    function populateLibrary() {
        page.acceptFolder("file:///Pictures/Wallpapers", page.folderContext());
        library.entries = [
            {
                path: "/Pictures/Wallpapers/coast.png",
                fileName: "coast.png",
                thumbnail: illustration.toDataURL("image/png"),
                status: "ready",
                message: ""
            },
            {
                path: "/Pictures/Wallpapers/coast-night.jpg",
                fileName: "coast-night.jpg",
                thumbnail: nightIllustration.toDataURL("image/png"),
                status: "ready",
                message: ""
            },
            {
                path: "/Pictures/Wallpapers/<long summer filename> 漢字.png",
                fileName: "<long summer filename> 漢字.png",
                thumbnail: illustration.toDataURL("image/png"),
                status: "ready",
                message: ""
            },
            {
                path: "/Pictures/Wallpapers/missing.jpg",
                fileName: "missing.jpg",
                thumbnail: "",
                status: "error",
                message: "This image could not be decoded."
            },
            {
                path: "/Pictures/Wallpapers/valley.png",
                fileName: "valley.png",
                thumbnail: "",
                status: "loading",
                message: ""
            },
            {
                path: "/Pictures/Wallpapers/evening.jpg",
                fileName: "evening.jpg",
                thumbnail: nightIllustration.toDataURL("image/png"),
                status: "ready",
                message: ""
            }
        ];
        library.totalCount = 30;
        library.pageCount = 2;
    }
    Settings.WallpaperPage {
        id: page
        anchors.fill: parent
        configuration: config
        runtime: runtime
        library: library
        active: root.fixtureReady
        layoutDirection: root.pageLayoutDirection
    }
    Component.onCompleted: {
        ShellTheme.previewMode = themeMode;
        illustration.requestPaint();
        nightIllustration.requestPaint();
    }
}
