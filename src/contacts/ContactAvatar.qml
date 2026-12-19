pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Rectangle {
    id: avatar

    required property string name
    property int size: 38
    property string cardPhoto: ""
    readonly property color tint: [ShellTheme.primary, ShellTheme.secondary,
        ShellTheme.companion, ShellTheme.tertiary][(name.charCodeAt(0) || 0) % 4]

    implicitWidth: size
    implicitHeight: size
    radius: ControlMetrics.structured ? 8 : size / 2
    color: ControlMetrics.highContrast ? ShellTheme.card : ShellTheme.overlay(tint, 0.26, ShellTheme.card)
    border.width: ControlMetrics.precise || ControlMetrics.highContrast ? 1 : 0
    border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outlineStrong
    Accessible.ignored: true

    Image {
        id: photo
        anchors.fill: parent
        source: avatar.cardPhoto.length <= 16384 && /^data:image\/jpeg;base64,[a-zA-Z0-9+/]+=*$/.test(avatar.cardPhoto)
            ? avatar.cardPhoto : ""
        sourceSize: Qt.size(avatar.size * Screen.devicePixelRatio, avatar.size * Screen.devicePixelRatio)
        fillMode: Image.PreserveAspectCrop
        cache: false
        visible: status === Image.Ready
        Accessible.ignored: true
    }

    Label {
        visible: !photo.visible
        anchors.centerIn: parent
        width: avatar.size - 4
        horizontalAlignment: Text.AlignHCenter
        font.pixelSize: Math.round(avatar.size * 0.36)
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        textFormat: Text.PlainText
        elide: Text.ElideRight
        text: {
            const parts = (avatar.name.trim() || "?").split(/\s+/);
            const start = Array.from(parts[0])[0];
            const end = parts.length > 1 ? Array.from(parts[parts.length - 1])[0] : "";
            return String(start + end).toLocaleUpperCase();
        }
    }
}
