pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var bluetooth
    required property var adapter
    required property bool canSwitch
    required property bool allowRename
    signal keyboardFocusRequested(Item control)

    readonly property string address: adapter?.address ?? ""
    readonly property string name: adapter?.name ?? ""
    readonly property bool selected: !!address && bluetooth?.deviceAdapter === address
    readonly property bool discoverable: adapter?.discoverable === true
    readonly property int seconds: bluetooth?.discoverableSeconds ?? -1
    readonly property double timeout: adapter?.discoverableTimeout ?? -1
    readonly property bool capTimeout: timeout === 0 || timeout > 180
    property bool editing: false
    visible: !!adapter && (allowRename || adapter.discoverable !== undefined)
    spacing: 6

    function duration(value: int): string {
        return Math.floor(value / 60) + ":" + String(value % 60).padStart(2, "0");
    }
    function cancelEdit() {
        editing = false;
        entry.clear();
    }
    onAddressChanged: if (editing) cancelEdit()
    onNameChanged: if (editing) cancelEdit()
    onVisibleChanged: if (!visible && editing) cancelEdit()
    onEnabledChanged: if (!enabled && editing) cancelEdit()

    RowLayout {
        Layout.fillWidth: true
        visible: root.allowRename && !root.editing
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: qsTr("Bluetooth name · %1").arg(root.name)
            textFormat: Text.PlainText
            elide: Text.ElideRight
            color: ShellTheme.onSurface
            font.family: ShellTheme.fontFamily
        }
        ShellButton {
            id: change
            objectName: "bluetoothChangeName"
            enabled: root.canSwitch && root.selected
            text: qsTr("Change name…")
            property string pressedAddress: ""
            onPressed: pressedAddress = root.address
            onClicked: {
                if (!visible || !enabled || pressedAddress !== root.address) return;
                entry.text = root.name;
                root.editing = true;
                entry.forceActiveFocus(Qt.TabFocusReason);
                entry.selectAll();
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(change)
        }
    }
    ShellTextField {
        id: entry
        objectName: "bluetoothAdapterNameField"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.allowRename && root.editing
        placeholderText: qsTr("Bluetooth name")
        Accessible.name: placeholderText
        readonly property bool valid: root.editing && root.bluetooth.validAdapterName(text)
        onAccepted: if (save.visible && save.enabled) save.click()
        Keys.onEscapePressed: cancel.click()
        onActiveFocusChanged: if (activeFocus) root.keyboardFocusRequested(entry)
    }
    Label {
        Layout.fillWidth: true
        visible: entry.visible && !entry.valid
        text: !entry.text.trim() ? qsTr("Enter a Bluetooth name.") : qsTr("Use a shorter name without control characters.")
        wrapMode: Text.Wrap
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.allowRename && root.editing
        ShellButton {
            id: cancel
            objectName: "bluetoothCancelName"
            Layout.fillWidth: true
            text: qsTr("Cancel")
            onClicked: {
                root.cancelEdit();
                change.forceActiveFocus(Qt.TabFocusReason);
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(cancel)
        }
        ShellButton {
            id: save
            objectName: "bluetoothSaveName"
            Layout.fillWidth: true
            enabled: root.canSwitch && root.selected && entry.valid && entry.text.trim() !== root.name
            text: qsTr("Save name")
            highlighted: true
            property string pressedAddress: ""
            onPressed: pressedAddress = root.address
            onClicked: {
                if (visible && enabled && pressedAddress === root.address)
                    root.bluetooth.renameAdapter(pressedAddress, entry.text.trim());
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(save)
        }
    }
    ShellButton {
        id: start
        objectName: "bluetoothVisibilityStart"
        Layout.fillWidth: true
        visible: root.adapter?.discoverable === false && root.timeout >= 0
        enabled: root.canSwitch && root.selected && root.adapter.powered && visible
        text: qsTr("Make discoverable for %1").arg(root.duration(root.capTimeout ? 180 : Math.max(0, root.timeout)))
        Accessible.description: explanation.visible ? explanation.text : ""
        property string pressedAddress: ""
        property double pressedTimeout: -1
        onPressed: {
            pressedAddress = root.address;
            pressedTimeout = root.timeout;
        }
        onClicked: {
            if (visible && enabled && pressedAddress === root.address && pressedTimeout === root.timeout)
                root.bluetooth.setDiscoverable(pressedAddress, true);
        }
        onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(start)
    }
    Label {
        id: explanation
        Layout.fillWidth: true
        visible: start.visible && root.capTimeout
        text: qsTr("Starting will set this adapter’s visibility timeout to three minutes.")
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.discoverable
        Label {
            objectName: "bluetoothVisibilityStatus"
            Layout.fillWidth: true
            text: root.selected && root.seconds > 0 ? qsTr("Discoverable · %1").arg(root.duration(root.seconds))
                : qsTr("Discoverable")
            wrapMode: Text.Wrap
            font.family: ShellTheme.fontFamily
            font.weight: Font.DemiBold
            color: ShellTheme.primary
        }
        ShellButton {
            id: stop
            objectName: "bluetoothVisibilityStop"
            enabled: root.selected && root.bluetooth.available && !root.bluetooth.busy && !root.bluetooth.loading
            text: qsTr("Stop")
            Accessible.description: qsTr("Stop Bluetooth discoverability")
            property string pressedAddress: ""
            onPressed: pressedAddress = root.address
            onClicked: {
                if (visible && enabled && pressedAddress === root.address)
                    root.bluetooth.setDiscoverable(pressedAddress, false);
            }
            onVisualFocusChanged: if (visualFocus) root.keyboardFocusRequested(stop)
        }
    }
}
