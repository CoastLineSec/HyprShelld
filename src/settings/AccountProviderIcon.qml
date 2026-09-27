import QtQuick
import QtQuick.Controls
import QtQuick.Window
import HyprShelld.UI

Item {
    id: root
    property string provider: ""
    implicitWidth: 40
    implicitHeight: 40
    // Provider marks and the calendar/server illustration are not directional.
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    readonly property real tileSize: Math.min(width, height)
    readonly property real tileRadius: tileSize / 4
    readonly property int rasterSize: Math.ceil(tileSize * Math.max(1, Screen.devicePixelRatio))
    readonly property color tileColor: provider === "nextcloud" ? "#0082c9"
        : provider === "yahoo" ? "#6001d2"
        : provider === "caldav" || logoSource.toString().length === 0 ? ShellTheme.primaryContainer : "#ffffff"
    // Raster assets already include clear space. Transparent marks need an inset.
    readonly property real logoInset: provider === "google" || provider === "microsoft" ? 0.2
        : provider === "nextcloud" ? 1 / 6 : provider === "fastmail" ? 0.12 : 0
    readonly property url logoSource: {
        switch (provider) {
        case "nextcloud": return Qt.resolvedUrl("providers/nextcloud.svg");
        case "google": return Qt.resolvedUrl("providers/google.png");
        case "microsoft": return Qt.resolvedUrl("providers/microsoft.svg");
        case "fastmail": return Qt.resolvedUrl("providers/fastmail.svg");
        case "icloud": return Qt.resolvedUrl("providers/icloud.png");
        case "yahoo": return Qt.resolvedUrl("providers/yahoo.svg");
        default: return "";
        }
    }
    Accessible.ignored: true
    Rectangle {
        id: tile
        objectName: "accountProviderTile"
        anchors.centerIn: parent
        width: root.tileSize
        height: width
        radius: root.tileRadius
        color: root.tileColor
        antialiasing: true
    }
    Image {
        id: logo
        objectName: "accountProviderImage"
        // Decode at the physical display size, including intrinsically small SVGs.
        sourceSize: Qt.size(root.rasterSize, -1)
        source: root.logoSource
        fillMode: Image.PreserveAspectFit
        smooth: true
        visible: false
        onStatusChanged: artwork.requestPaint()
        onImplicitWidthChanged: artwork.requestPaint()
        onImplicitHeightChanged: artwork.requestPaint()
        Accessible.ignored: true
    }
    Canvas {
        id: artwork
        objectName: "accountProviderArtwork"
        anchors.fill: tile
        visible: root.logoSource.toString().length > 0
        antialiasing: true
        // A small CPU-backed clip also works with Qt's software renderer.
        // Rectangle.clip alone clips to a square, not its rounded outline.
        // Canvas coordinates stay logical; Qt applies the window's pixel ratio.
        onCanvasSizeChanged: requestPaint()
        onVisibleChanged: requestPaint()
        property url loadedSource: ""
        function loadArtwork() {
            if (!available) return;
            if (loadedSource.toString().length > 0) unloadImage(loadedSource);
            loadedSource = root.logoSource;
            if (loadedSource.toString().length > 0)
                loadImage(loadedSource, Qt.size(root.rasterSize, -1));
            requestPaint();
        }
        onAvailableChanged: if (available) loadArtwork()
        onImageLoaded: requestPaint()
        Connections {
            target: root
            function onLogoSourceChanged() { artwork.loadArtwork(); }
            function onRasterSizeChanged() { artwork.loadArtwork(); }
        }
        onPaint: {
            const ctx = getContext("2d");
            ctx.reset();
            ctx.clearRect(0, 0, canvasSize.width, canvasSize.height);
            if (logo.status !== Image.Ready || !isImageLoaded(root.logoSource)
                || logo.implicitWidth <= 0 || logo.implicitHeight <= 0 || width <= 0 || height <= 0) return;
            ctx.beginPath();
            ctx.roundedRect(0, 0, width, height, root.tileRadius, root.tileRadius);
            ctx.clip();
            const available = width * (1 - 2 * root.logoInset);
            const factor = available / Math.max(logo.implicitWidth, logo.implicitHeight);
            const w = logo.implicitWidth * factor;
            const h = logo.implicitHeight * factor;
            ctx.drawImage(root.logoSource, (width - w) / 2, (height - h) / 2, w, h);
        }
    }
    Loader {
        objectName: "accountProviderCalDav"
        anchors.centerIn: parent
        width: 40
        height: 40
        scale: root.tileSize / 40
        active: root.provider === "caldav"
        visible: active
        sourceComponent: Component {
            Rectangle {
                radius: 10
                color: ShellTheme.primaryContainer
                Accessible.ignored: true
                Rectangle {
                    x: 7; y: 9; width: 24; height: 24
                    radius: 4
                    color: ShellTheme.card
                    border.width: 1.5
                    border.color: ShellTheme.primaryContainerForeground
                }
                Rectangle {
                    x: 8; y: 15; width: 22; height: 2
                    color: ShellTheme.primaryContainerForeground
                }
                Repeater {
                    model: 2
                    Rectangle {
                        required property int index
                        x: 12 + index * 12; y: 6; width: 2; height: 7
                        radius: 1
                        color: ShellTheme.primaryContainerForeground
                    }
                }
                Repeater {
                    model: 4
                    Rectangle {
                        required property int index
                        x: 12 + (index % 2) * 6; y: 20 + Math.floor(index / 2) * 6
                        width: 3; height: 3; radius: 0.75
                        color: ShellTheme.primaryContainerForeground
                    }
                }
                // Two server bays distinguish a connection from a date widget.
                Rectangle {
                    x: 21; y: 23; width: 15; height: 13
                    radius: 3
                    color: ShellTheme.primary
                    border.width: 1.5
                    border.color: ShellTheme.primaryContainer
                    Repeater {
                        model: 2
                        Rectangle {
                            required property int index
                            x: 4; y: 4 + index * 4; width: 7; height: 1.5
                            radius: 0.75
                            color: ShellTheme.primaryForeground
                        }
                    }
                }
            }
        }
    }
    Rectangle {
        objectName: "accountProviderFallback"
        anchors.fill: tile
        visible: root.logoSource.toString().length === 0 && root.provider !== "caldav"
        radius: root.tileRadius
        color: ShellTheme.primaryContainer
        Label {
            anchors.centerIn: parent
            text: "?"
            color: ShellTheme.primaryContainerForeground
            font.pixelSize: parent.height / 2
            Accessible.ignored: true
        }
    }
}
