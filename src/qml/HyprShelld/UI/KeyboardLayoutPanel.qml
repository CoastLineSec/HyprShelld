pragma ComponentBehavior: Bound

import QtQuick

FocusScope {
    id: root

    property var keyboard: null
    property string deviceName: keyboard?.device ?? ""
    property bool switching: false
    property string error: ""
    readonly property var layouts: keyboard?.layouts ?? []
    signal layoutRequested(int index)
    signal dismissRequested()
    signal settingsRequested()

    objectName: "keyboardLayoutPanel"
    implicitWidth: 312
    implicitHeight: content.implicitHeight + 20
    focus: true
    clip: true
    Keys.onEscapePressed: dismissRequested()
    Keys.onBackPressed: dismissRequested()

    function focusRow(index: int) {
        const row = choices.itemAt(index);
        (row ?? settings).forceActiveFocus(Qt.TabFocusReason);
    }

    function lockState(value: var): string {
        return value === true ? qsTr("On") : value === false ? qsTr("Off") : qsTr("Unavailable");
    }

    Column {
        id: content
        x: 10
        y: 10
        width: parent.width - 20
        spacing: 4

        Text {
            width: parent.width
            leftPadding: 6
            text: root.keyboard?.name || qsTr("Keyboard Layout")
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
        }
        Text {
            objectName: "keyboardLayoutDevice"
            width: parent.width
            leftPadding: 6
            visible: text.length > 0
            text: root.deviceName
            textFormat: Text.PlainText
            elide: Text.ElideMiddle
            font.family: ShellTheme.fontFamily
            font.pixelSize: 12
            color: ShellTheme.onSurfaceMuted
        }
        Text {
            objectName: "keyboardLockStatus"
            width: parent.width
            leftPadding: 6
            visible: !!root.keyboard?.available
            text: qsTr("Caps Lock %1   ·   Num Lock %2").arg(root.lockState(root.keyboard?.capsLock)).arg(root.lockState(root.keyboard?.numLock))
            wrapMode: Text.Wrap
            font.family: ShellTheme.fontFamily
            font.pixelSize: 12
            color: ShellTheme.onSurfaceMuted
        }

        Repeater {
            id: choices
            model: root.layouts.length
            delegate: ShellButton {
                id: choice
                required property int index
                readonly property bool current: index === root.keyboard?.index
                objectName: "keyboardLayoutChoice-" + index
                width: content.width
                height: 40
                focus: current
                flat: !current
                highlighted: current
                text: (index + 1) + "   " + (root.layouts[index]?.label ?? "")
                Accessible.checkable: true
                Accessible.checked: current
                contentItem: Text {
                    text: choice.text + (choice.current ? "   ✓" : "")
                    textFormat: Text.PlainText
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 14
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    color: choice.current ? ShellTheme.primaryForeground : ShellTheme.onSurface
                }
                Keys.onUpPressed: root.focusRow(index - 1)
                Keys.onDownPressed: root.focusRow(index + 1)
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                onClicked: {
                    if (root.switching || !root.enabled)
                        return;
                    if (current)
                        root.dismissRequested();
                    else
                        root.layoutRequested(index);
                }
            }
        }
        Text {
            objectName: "keyboardLayoutMessage"
            width: parent.width
            leftPadding: 6
            visible: text.length > 0
            text: root.error || (root.layouts.length === 0 ? qsTr("No selectable layouts reported by Hyprland.") : "")
            wrapMode: Text.Wrap
            font.family: ShellTheme.fontFamily
            font.pixelSize: 13
            color: root.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
        }
        ShellButton {
            id: settings
            objectName: "keyboardInputSettings"
            width: parent.width
            height: 40
            text: qsTr("Input settings")
            focus: root.layouts.length === 0
            Keys.onUpPressed: root.focusRow(root.layouts.length - 1)
            Keys.onDownPressed: root.focusRow(0)
            Keys.onReturnPressed: click()
            Keys.onEnterPressed: click()
            onClicked: root.settingsRequested()
        }
    }
}
