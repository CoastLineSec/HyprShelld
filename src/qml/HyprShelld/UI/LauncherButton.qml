pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

Item {
    id: root

    property string outputName: ""
    property bool interactive: true
    property bool keyboardNavigationEnabled: true
    property bool animationsEnabled: true

    signal requested()

    objectName: "launcherButton"
    implicitWidth: 40
    implicitHeight: 40

    AbstractButton {
        font.family: ShellTheme.fontFamily
        id: button

        objectName: "launcherButtonControl"
        anchors.fill: parent
        enabled: root.interactive
        hoverEnabled: enabled
        focusPolicy: root.keyboardNavigationEnabled && enabled
            ? Qt.StrongFocus
            : Qt.NoFocus
        padding: 0

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Open Launcher")
        Accessible.description: root.outputName.length > 0
            ? qsTr("Open the application launcher on %1").arg(
                root.outputName
            )
            : qsTr("Open the application launcher")
        Accessible.ignored: !enabled

        onClicked: root.requested()

        background: BarWidgetBackground {
            control: button
            height: parent.height
            animationsEnabled: root.animationsEnabled
        }

        contentItem: Item {
            Grid {
                id: glyph

                objectName: "launcherButtonGlyph"
                anchors.centerIn: parent
                columns: 3
                rows: 3
                spacing: 2
                scale: button.down ? 0.9 : 1

                Repeater {
                    model: 9

                    delegate: Rectangle {
                        required property int index

                        objectName: "launcherButtonGlyphDot-" + index
                        width: 3
                        height: 3
                        radius: 1
                        color: button.enabled
                            ? ShellTheme.onSurface
                            : ShellTheme.onSurfaceDisabled
                    }
                }

                Behavior on scale {
                    enabled: root.animationsEnabled && ControlMetrics.motionEnabled

                    NumberAnimation {
                        duration: ControlMetrics.feedbackDuration
                        easing.type: ControlMetrics.easing
                    }
                }
            }
        }

        ToolTip {
            parent: button
            popupType: Popup.Window
            visible: button.hovered && button.enabled
            text: qsTr("Launcher")
            delay: 500
        }
    }
}
