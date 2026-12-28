pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts
import QtQml

Rectangle {
    id: root

    required property string appId
    property string title: appId
    default property alias actions: tools.data
    readonly property var host: root.Window.window
    readonly property bool maximized: host?.visibility === Window.Maximized
    readonly property bool tight: width < 420
    implicitHeight: 56
    implicitWidth: 300
    color: ShellTheme.header

    function toggleSize() {
        if (maximized)
            host.showNormal();
        else
            host?.showMaximized();
    }

    readonly property Binding appBinding: Binding {
        target: ShellTheme
        property: "applicationId"
        value: root.appId
        when: !!root.appId
    }

    children: [
        MouseArea {
            anchors.fill: parent
            onDoubleClicked: root.toggleSize()
            onPositionChanged: if (pressed) root.host?.startSystemMove()
        },
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: root.tight ? 10 : 18
            anchors.rightMargin: 10
            spacing: root.tight ? 3 : 9
            Image {
                source: ShellTheme.appIcon(root.appId)
                sourceSize: Qt.size(54, 54)
                Layout.preferredWidth: 27
                Layout.preferredHeight: 27
                mipmap: true
            }
            Text {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                text: root.title
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 17
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
            RowLayout {
                id: tools
                spacing: root.tight ? 2 : 6
            }
            Rectangle {
                visible: tools.visibleChildren.length > 0
                color: ShellTheme.divider
                implicitWidth: 1
                implicitHeight: 21
                Layout.leftMargin: root.tight ? 0 : 6
            }
            Row {
                ShellAction {
                    glyph: "minus"
                    glyphSize: 15
                    hint: qsTr("Minimize")
                    onClicked: root.host?.showMinimized()
                }
                ShellAction {
                    glyph: root.maximized ? "copy" : "square"
                    glyphSize: 13
                    hint: root.maximized ? qsTr("Restore") : qsTr("Maximize")
                    onClicked: root.toggleSize()
                }
                ShellAction {
                    glyph: "x"
                    glyphSize: 16
                    hint: qsTr("Close")
                    onClicked: root.host?.close()
                }
            }
        },
        Rectangle {
            anchors.bottom: parent.bottom
            width: parent.width
            height: 1
            color: ShellTheme.divider
        },
        Item {
            parent: root.host?.contentItem ?? null
            anchors.fill: parent
            z: 10000
            Repeater {
                model: root.host && !root.maximized ? [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                    Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                    Qt.RightEdge | Qt.BottomEdge, Qt.LeftEdge | Qt.BottomEdge] : []
                delegate: MouseArea {
                    required property int modelData
                    readonly property bool horizontal: !!(modelData & (Qt.LeftEdge | Qt.RightEdge))
                    readonly property bool vertical: !!(modelData & (Qt.TopEdge | Qt.BottomEdge))
                    x: modelData & Qt.RightEdge ? (parent?.width ?? 0) - width : 0
                    y: modelData & Qt.BottomEdge ? (parent?.height ?? 0) - height : 0
                    width: horizontal ? (vertical ? 8 : 4) : (parent?.width ?? 0)
                    height: vertical ? (horizontal ? 8 : 4) : (parent?.height ?? 0)
                    cursorShape: !vertical ? Qt.SizeHorCursor : !horizontal ? Qt.SizeVerCursor
                        : !!(modelData & Qt.LeftEdge) === !!(modelData & Qt.TopEdge) ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                    onPressed: root.host?.startSystemResize(modelData)
                }
            }
        }
    ]
}
