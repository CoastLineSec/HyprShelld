import QtQuick

Item {
    id: root
    required property string desktopId
    required property string label
    required property int iconSize
    property url fallbackIcon: ""
    property bool running: false
    property bool active: false
    property string edge: "bottom"
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property string artwork: ShellTheme.desktopIcon(desktopId)
    implicitWidth: iconSize
    implicitHeight: iconSize

    Image {
        id: icon
        anchors.fill: parent
        source: root.artwork || root.fallbackIcon
        sourceSize: Qt.size(root.iconSize * 2, root.iconSize * 2)
        mipmap: true
        opacity: root.enabled ? 1 : 0.5
        fillMode: Image.PreserveAspectFit
    }
    Text {
        anchors.fill: parent
        visible: icon.status !== Image.Ready
        text: root.label.charAt(0).toUpperCase()
        textFormat: Text.PlainText
        clip: true
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        font.pixelSize: root.iconSize
        color: root.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
    }
    Rectangle {
        x: root.vertical ? (root.edge === "left" ? -6 : parent.width + 2) : (parent.width - width) / 2
        y: !root.vertical ? (root.edge === "top" ? -6 : parent.height + 2) : (parent.height - height) / 2
        visible: root.running
        width: root.active ? (root.vertical ? 3 : 18) : 4
        height: root.active ? (root.vertical ? 18 : 3) : 4
        radius: 2
        color: root.active ? ShellTheme.primary : ShellTheme.onSurfaceDisabled
    }
}
