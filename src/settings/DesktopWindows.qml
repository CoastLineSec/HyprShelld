pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

// Two illustrative windows make the inner gap and inactive opacity visible.
// Never copy user windows, titles or document contents into a settings preview.
Item {
    id: root
    required property var desktop
    required property string mode
    readonly property var outer: desktop.gapsOut
    readonly property var inner: desktop.gapsIn
    readonly property real unit: Math.max(1, Math.min(width / 1000, height / 620))
    function tone(role: string): color { return desktop.colorFor(mode, role); }

    Item {
        id: area
        width: parent.width * 0.68
        height: parent.height * 0.62
        anchors.centerIn: parent

        Repeater {
            model: 2
            delegate: Item {
                id: pane
                required property int index
                readonly property bool focused: index === 0
                readonly property real division: area.width * 0.61
                readonly property real startX: focused ? root.outer[3] : division + root.inner[3]
                readonly property real endX: focused ? division - root.inner[1] : area.width - root.outer[1]
                x: startX
                y: root.outer[0]
                width: Math.max(0, endX - startX)
                height: Math.max(0, area.height - y - root.outer[2])
                readonly property int radius: root.desktop.radius
                readonly property int line: root.desktop.borderWidth
                opacity: focused ? root.desktop.opacityActive : root.desktop.opacityInactive
                Repeater {
                    model: root.desktop.shadow ? 3 : 0
                    delegate: Rectangle {
                        required property int index
                        readonly property real spread: (index + 1) * root.desktop.shadowRange / 3
                        anchors.fill: parent
                        anchors.margins: -spread
                        radius: pane.radius + spread
                        color: root.tone("shadow")
                        opacity: 0.38
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    objectName: pane.focused ? "previewActiveWindow" : "previewInactiveWindow"
                    radius: pane.radius
                    color: root.desktop.blur ? Qt.alpha(root.tone("canvas"), 0.91) : root.tone("canvas")
                    border.width: pane.line
                    border.color: root.tone(pane.focused ? "primary" : "outline")
                    clip: true

                    Rectangle {
                        id: title
                        x: pane.line
                        y: x
                        width: parent.width - 2 * x
                        height: Math.min(parent.height / 3, 64 * root.unit)
                        topLeftRadius: Math.max(0, pane.radius - x)
                        topRightRadius: topLeftRadius
                        color: root.tone("surfaceContainerHighest")
                        Row {
                            x: 20 * root.unit
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 12 * root.unit
                            Image {
                                width: 32 * root.unit
                                height: width
                                source: ShellTheme.appIcon(pane.focused ? "Settings" : "Files", root.mode)
                                mipmap: true
                            }
                            Text {
                                text: pane.focused ? qsTr("Settings") : qsTr("Files")
                                color: root.tone("onSurface")
                                font.family: root.desktop.fontFamily
                                font.pixelSize: 25 * root.unit
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    Rectangle {
                        visible: pane.focused
                        x: pane.line
                        y: title.y + title.height
                        height: parent.height - y - x
                        width: parent.width * 0.27
                        bottomLeftRadius: title.topLeftRadius
                        color: root.tone("well")
                        Rectangle {
                            width: parent.width * 0.8
                            height: 24 * root.unit
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: 40 * root.unit
                            radius: height / 3
                            color: root.tone("primary")
                        }
                    }
                    Column {
                        x: parent.width * (pane.focused ? 0.33 : 0.1)
                        y: title.height + 36 * root.unit
                        width: parent.width * (pane.focused ? 0.6 : 0.8)
                        spacing: 18 * root.unit
                        Repeater {
                            model: ["primary", "companion", "track"]
                            Rectangle {
                                required property string modelData
                                width: parent.width
                                height: Math.max(1, pane.height * 0.12)
                                radius: Math.min(height / 4, 12 * root.unit)
                                color: root.tone("card")
                                border.width: 1
                                border.color: root.tone("outline")
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    x: parent.width * 0.08
                                    width: parent.width * (pane.focused ? 0.62 : 0.47)
                                    height: Math.min(parent.height / 2, 16 * root.unit)
                                    radius: height / 2
                                    color: root.tone(parent.modelData)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
