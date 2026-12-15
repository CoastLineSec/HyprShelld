pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property KeepAwakeButton trigger
    readonly property var provider: trigger?.provider
    readonly property bool isOn: trigger?.isOn ?? false
    readonly property string scope: trigger?.displaySettings.scope ?? ""
    signal dismissRequested()
    signal settingsRequested()

    objectName: "keepAwakePanel"
    implicitWidth: 312
    implicitHeight: content.implicitHeight + 24
    clip: true
    focus: true
    Keys.onEscapePressed: dismissRequested()
    Keys.onBackPressed: dismissRequested()

    component Detail: Label {
        Layout.fillWidth: true
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        color: ShellTheme.onSurfaceMuted
    }

    ScrollView {
        id: viewport
        anchors.fill: parent
        padding: 12
        contentWidth: availableWidth
        contentHeight: content.implicitHeight
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: content
            width: viewport.availableWidth
            spacing: 6
            RowLayout {
                Layout.fillWidth: true
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 2
                    Detail {
                        text: qsTr("Keep Awake")
                        font.weight: Font.DemiBold
                        font.pixelSize: 16
                        color: ShellTheme.onSurface
                    }
                    Detail {
                        objectName: "keepAwakeState"
                        text: root.trigger?.statusText ?? ""
                    }
                }
                ShellSwitch {
                    id: toggle
                    objectName: "keepAwakeToggle"
                    Accessible.name: qsTr("Keep Awake")
                    Accessible.description: root.trigger?.summary ?? ""
                    enabled: root.enabled && !!root.provider && !root.provider.busy && (root.isOn || !!root.trigger?.canStart)
                    focus: enabled
                    checkable: false
                    checked: root.isOn
                    onClicked: if (enabled) root.trigger?.toggleSession()
                }
            }
            Detail {
                objectName: "keepAwakeScope"
                text: root.trigger?.scopeText(root.isOn ? root.provider.scope : root.scope) ?? ""
            }
            Detail {
                objectName: "keepAwakeError"
                text: root.provider?.errorMessage ?? ""
                visible: text.length > 0
                maximumLineCount: 3
                elide: Text.ElideRight
                color: ShellTheme.error
                Accessible.role: Accessible.AlertMessage
            }
            Detail {
                Layout.topMargin: 4
                text: root.isOn ? qsTr("Restart for") : qsTr("Start for")
                color: ShellTheme.onSurface
                font.weight: Font.DemiBold
            }
            Detail {
                visible: root.isOn && root.provider.scope !== root.scope
                text: qsTr("Restarting will use this widget’s setting. %1.").arg(root.trigger?.scopeText(root.scope) ?? "")
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 2
                uniformCellWidths: true
                rowSpacing: 6
                columnSpacing: 6
                Repeater {
                    model: ["15", "30", "60", "120", "indefinite"]
                    delegate: ShellButton {
                        required property string modelData
                        objectName: "keepAwakeDuration-" + modelData
                        Layout.columnSpan: modelData === "indefinite" ? 2 : 1
                        Layout.fillWidth: true
                        enabled: root.enabled && !!root.trigger?.canStart
                        text: root.trigger?.durationText(modelData) ?? ""
                        highlighted: root.isOn && root.provider.scope === root.scope && root.provider.duration === modelData
                        Accessible.description: root.isOn ? qsTr("Replace the current timer") : qsTr("Start Keep Awake")
                        onClicked: if (enabled) root.provider.start(modelData, root.scope)
                    }
                }
            }
            Detail {
                objectName: "keepAwakeLockNotice"
                text: qsTr("Automatic locking may pause. You can still lock or suspend manually. Locking ends Keep Awake.")
                font.pixelSize: 12
            }
            ShellButton {
                objectName: "keepAwakeSettings"
                Layout.fillWidth: true
                focus: !toggle.enabled
                text: qsTr("Bar settings")
                onClicked: if (enabled) root.settingsRequested()
            }
        }
    }
}
