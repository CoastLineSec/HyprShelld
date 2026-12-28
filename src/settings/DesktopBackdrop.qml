pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Rectangle {
    id: root

    property var wallpaper: null
    property string mode: ShellTheme.effectiveMode
    property real displayWidth: width
    property real displayHeight: height
    property color fallback: ShellTheme.well
    property url source: mode === "dark" ? wallpaper?.darkSource ?? "" : wallpaper?.lightSource ?? ""
    property size imageSize: (mode === "dark" ? wallpaper?.darkSize : wallpaper?.lightSize) ?? Qt.size(0, 0)
    property string fit: (mode === "dark" ? wallpaper?.dark.fit : wallpaper?.light.fit) ?? "cover"
    readonly property alias status: first.status
    readonly property alias fillMode: first.fillMode
    readonly property bool split: mode === "automatic" && !!wallpaper && !wallpaper.shared

    color: first.status === Image.Ready ? "black" : fallback
    clip: true

    // Tile in logical display units. The helper supplies original dimensions
    // separately because its preview texture is limited to 512 pixels per side.
    component LayerImage: Image {
        required property string fitting
        required property size dimensions
        readonly property real factor: fitting === "tile" && dimensions.width > 0 && implicitWidth > 0
            ? Math.max(1, dimensions.width * root.width / Math.max(1, root.displayWidth)) / implicitWidth : 1
        scale: factor
        transformOrigin: Item.TopLeft
        width: root.width / factor
        height: root.height / factor
        fillMode: fitting === "contain" ? Image.PreserveAspectFit : fitting === "tile" ? Image.Tile : Image.PreserveAspectCrop
        horizontalAlignment: fitting === "tile" ? Image.AlignLeft : Image.AlignHCenter
        verticalAlignment: fitting === "tile" ? Image.AlignTop : Image.AlignVCenter
        asynchronous: true
        cache: false
        smooth: true
    }
    LayerImage {
        id: first
        objectName: "wallpaperPreviewImage"
        source: root.source
        fitting: root.fit
        dimensions: root.imageSize
    }
    Rectangle {
        visible: root.split
        x: Math.round(root.width / 2)
        width: root.width - x
        height: root.height
        clip: true
        color: second.status === Image.Ready ? "black" : root.fallback
        LayerImage {
            id: second
            x: -parent.x
            source: root.split ? root.wallpaper.darkSource : ""
            fitting: root.split ? root.wallpaper.dark.fit : "cover"
            dimensions: root.split ? root.wallpaper.darkSize : Qt.size(0, 0)
        }
    }
}
