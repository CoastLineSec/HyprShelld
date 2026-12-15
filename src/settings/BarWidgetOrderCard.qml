pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import QtQuick.Layouts
import "BarWidgetOrder.js" as WidgetOrder

Frame {
    id: root

    required property var order
    required property bool writable
    signal moveRequested(string region, string instanceId, int step)
    signal configureTimeRequested(string instanceId)
    signal configureDeviceRequested(string instanceId, string factory)
    signal bluetoothSettingsRequested()
    signal keyboardProfilesRequested()
    signal configureTrayRequested()
    signal duplicateWidgetRequested(string instanceId)
    signal removeWidgetRequested(string instanceId)
    signal splitClockRequested(string instanceId)
    signal combineClocksRequested(string anchorId, string peerId)
    signal clockVisibilityRequested(string instanceId, bool visible)
    signal transferRequested(string source, string instanceId, string destination)
    readonly property var regions: ["start", "center", "end"]
    readonly property var regionLabels: [qsTr("Start"), qsTr("Center"), qsTr("End")]
    property string focusAfterMove: ""
    property int focusDirection: 0
    property string clockActionFocus: ""

    signal restoreClockFocus(string instanceId, string action)
    function rememberClockFocus(id, action) {
        focusAfterMove = id;
        clockActionFocus = action;
    }

    signal restoreRequested(string instanceId, int step)
    function restoreMoveFocus() {
        if (focusAfterMove && writable && visible) {
            if (clockActionFocus)
                restoreClockFocus(focusAfterMove, clockActionFocus);
            else
                restoreRequested(focusAfterMove, focusDirection);
            clockActionFocus = "";
            focusAfterMove = "";
        }
    }
    onOrderChanged: {
        if (removal.visible && removal.sourceOrder !== order)
            removal.close();
        if (chooser.visible && chooser.sourceOrder !== order)
            chooser.close();
        Qt.callLater(restoreMoveFocus);
    }
    onWritableChanged: { if (writable) Qt.callLater(restoreMoveFocus); }
    onVisibleChanged: {
        if (!visible) {
            focusAfterMove = "";
            clockActionFocus = "";
            chooser.close();
            removal.close();
        }
    }

    ShellDialog {
        id: chooser
        objectName: "barCombineChooser"
        property string anchorId
        property var sourceOrder: null
        property var candidates: []
        function choose(id, peers) {
            anchorId = id;
            sourceOrder = root.order;
            candidates = peers.map(peer => ({
                id: peer.id,
                label: qsTr("%1 — %2, position %3").arg(peer.name)
                    .arg(root.regionLabels[root.regions.indexOf(peer.region)]).arg(peer.position)
            }));
            picker.currentIndex = -1;
            open();
        }

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(380, parent ? parent.width - 16 : 380)
        modal: true
        title: qsTr("Combine here")
        closePolicy: Popup.CloseOnEscape
        onOpened: picker.forceActiveFocus(Qt.TabFocusReason)

        contentItem: ColumnLayout {
            Label {
                Layout.fillWidth: true
                text: qsTr("Widget to combine")
                wrapMode: Text.Wrap
            }
            ShellComboBox {
                id: picker
                objectName: "barCombinePeer"
                Layout.fillWidth: true
                Accessible.name: qsTr("Widget to combine")
                model: chooser.candidates
                textRole: "label"
                valueRole: "id"
                displayText: currentIndex < 0 ? qsTr("Choose a widget") : currentText
            }
        }
        footer: BarWidgetDialogFooter {
            cancelName: "barCancelCombine"
            actionName: "barConfirmCombine"
            actionText: qsTr("Combine")
            actionEnabled: root.writable && chooser.sourceOrder === root.order && picker.currentIndex >= 0
            actionFirst: true
            onCancelled: chooser.reject()
            onTriggered: chooser.accept()
        }
        onAccepted: {
            if (root.writable && root.order === sourceOrder && picker.currentIndex >= 0) {
                root.rememberClockFocus(anchorId, "placement");
                root.combineClocksRequested(anchorId, picker.currentValue);
            }
        }
        onClosed: {
            sourceOrder = null;
            candidates = [];
        }
    }

    ShellDialog {
        id: removal
        objectName: "bar" + copyKind + "Removal"
        property string copyKind: "Monitor"
        property string target
        property var sourceOrder: null
        function confirm(row) {
            sourceOrder = root.order;
            target = row.id;
            copyKind = row.copyKind;
            message.text = qsTr("Remove the widget at %1, position %2? Only this widget’s settings will be deleted.")
                .arg(root.regionLabels[root.regions.indexOf(row.region)]).arg(row.position);
            open();
        }

        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(380, parent ? parent.width - 16 : 380)
        modal: true
        title: copyKind === "Keyboard" ? qsTr("Remove Keyboard Layout?") : qsTr("Remove System Monitor?")
        closePolicy: Popup.CloseOnEscape
        onOpened: removalButtons.focusCancel()
        contentItem: Label {
            id: message
            wrapMode: Text.Wrap
        }
        footer: BarWidgetDialogFooter {
            id: removalButtons
            cancelName: "barCancel" + removal.copyKind + "Removal"
            actionName: "barConfirm" + removal.copyKind + "Removal"
            actionText: qsTr("Remove")
            actionEnabled: root.writable && removal.sourceOrder === root.order
            actionFirst: true
            highlightAction: false
            onCancelled: removal.reject()
            onTriggered: removal.accept()
        }
        onAccepted: {
            if (root.writable && sourceOrder === root.order)
                root.removeWidgetRequested(target);
        }
        onClosed: sourceOrder = null
    }

    objectName: "barWidgetOrderCard"
    padding: 22
    background: Rectangle {
        color: root.palette.base
        radius: 16
        border.color: root.palette.mid
    }

    contentItem: ColumnLayout {
        spacing: 8

        Label {
            text: qsTr("Widget order")
            font.pixelSize: 20
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Label {
            visible: !root.order || root.order.protectedLayout
            text: !root.order ? qsTr("Widget positions are unavailable.")
                : qsTr("This bar layout is read-only because a saved widget package is missing or has changed.")
            Layout.fillWidth: true
            wrapMode: Text.Wrap
        }
        Repeater {
            model: root.order ? root.regions : []
            delegate: ColumnLayout {
                id: group
                required property string modelData
                readonly property var rows: root.order?.[modelData] || []
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.topMargin: 6
                    text: root.regionLabels[root.regions.indexOf(group.modelData)]
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Label {
                    visible: group.rows.length === 0
                    text: qsTr("No widgets")
                    color: root.palette.placeholderText
                }
                Repeater {
                    model: group.rows
                    delegate: GridLayout {
                        id: row
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true
                        readonly property bool compact: width < 360
                        readonly property bool device: modelData.deviceOptions === true
                        readonly property bool clockEditable: !!root.order && !root.order.protectedLayout
                            && root.writable && modelData.available && modelData.packageEnabled === true
                        columns: compact ? 2 : 4
                        rowSpacing: 2

                        Label {
                            Layout.row: 0
                            Layout.column: 0
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: row.modelData.enabled ? row.modelData.name
                                : !row.modelData.available ? qsTr("%1 (unavailable)").arg(row.modelData.name)
                                : row.modelData.clockMode && row.modelData.packageEnabled ? qsTr("%1 (hidden)").arg(row.modelData.name)
                                : qsTr("%1 (disabled)").arg(row.modelData.name)
                            elide: Text.ElideRight
                        }
                        Repeater {
                            model: [-1, 1]
                            delegate: ShellButton {
                                id: moveButton
                                required property int modelData
                                required property int index
                                Layout.row: row.compact ? 1 : 0
                                Layout.column: row.compact ? index : index + 1
                                objectName: (modelData < 0 ? "barWidgetEarlier-" : "barWidgetLater-") + row.modelData.id
                                text: modelData < 0 ? qsTr("Earlier") : qsTr("Later")
                                Accessible.name: modelData < 0 ? qsTr("Move %1 earlier").arg(row.modelData.name)
                                    : qsTr("Move %1 later").arg(row.modelData.name)
                                enabled: !!row && !!group && root.writable && !!root.order && !root.order.protectedLayout
                                    && WidgetOrder.neighbor(group.rows, row.index, modelData) >= 0
                                Connections {
                                    target: root
                                    function onRestoreRequested(instanceId, step) {
                                        if (step === 0 || !moveButton.enabled || row.modelData.id !== instanceId)
                                            return;
                                        if (moveButton.modelData === step || WidgetOrder.neighbor(group.rows, row.index, step) < 0)
                                            moveButton.forceActiveFocus(Qt.TabFocusReason);
                                    }
                                }
                                onClicked: {
                                    if (visualFocus) {
                                        root.focusAfterMove = row.modelData.id;
                                        root.focusDirection = modelData;
                                    }
                                    root.moveRequested(group.modelData, row.modelData.id, modelData);
                                }
                            }
                        }
                        Flow {
                            Layout.row: row.compact ? 2 : 1
                            Layout.column: 0
                            Layout.columnSpan: row.columns
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredWidth: 0
                            Layout.preferredHeight: childrenRect.height
                            visible: row.device || row.modelData.factory === "time" || row.modelData.factory === "system-tray"
                                || row.modelData.factory === "bluetooth"
                            spacing: 4

                            ShellButton {
                                readonly property bool tray: row.modelData.factory === "system-tray"
                                objectName: (tray ? "barConfigureTray-" : row.device ? "barConfigureDevice-" : "barConfigureTime-") + row.modelData.id
                                visible: tray || row.device || row.modelData.factory === "time"
                                enabled: tray ? row.modelData.available
                                    : root.writable && row.modelData.available && !root.order?.protectedLayout
                                text: qsTr("Configure…")
                                Accessible.name: qsTr("Configure %1").arg(row.modelData.name)
                                onClicked: {
                                    if (tray)
                                        root.configureTrayRequested();
                                    else if (row.device)
                                        root.configureDeviceRequested(row.modelData.id, row.modelData.factory);
                                    else
                                        root.configureTimeRequested(row.modelData.id);
                                }
                            }
                            ShellButton {
                                objectName: "barDuplicate" + row.modelData.copyKind + "-" + row.modelData.id
                                visible: !!row.modelData.copyKind
                                enabled: root.writable && row.modelData.enabled && !root.order?.protectedLayout
                                    && root.order?.canDuplicate === true
                                text: qsTr("Duplicate")
                                Accessible.name: qsTr("Duplicate %1").arg(row.modelData.name)
                                onClicked: root.duplicateWidgetRequested(row.modelData.id)
                            }
                            ShellButton {
                                objectName: "barRemove" + row.modelData.copyKind + "-" + row.modelData.id
                                visible: !!row.modelData.copyKind && root.order?.copyCounts?.[row.modelData.copyKind] > 1
                                enabled: root.writable && row.modelData.enabled && !root.order?.protectedLayout
                                text: qsTr("Remove…")
                                Accessible.name: qsTr("Remove %1").arg(row.modelData.name)
                                onClicked: removal.confirm(row.modelData)
                            }
                            ShellButton {
                                objectName: "barBluetoothSettings-" + row.modelData.id
                                visible: row.modelData.factory === "bluetooth"
                                enabled: row.modelData.available
                                text: qsTr("Bluetooth settings")
                                onClicked: root.bluetoothSettingsRequested()
                            }
                            ShellButton {
                                objectName: "barKeyboardProfiles-" + row.modelData.id
                                visible: row.modelData.factory === "keyboard-layout"
                                enabled: row.modelData.available
                                text: qsTr("Keyboard profiles")
                                onClicked: root.keyboardProfilesRequested()
                            }
                            ShellButton {
                                id: clockPlacement
                                readonly property bool combined: row.modelData.clockMode === "date-time"
                                readonly property var peers: !combined && row.modelData.clockMode
                                    ? WidgetOrder.clockPeers(root.order, row.modelData.id) : []
                                objectName: (combined ? "barSeparateClock-" : "barCombineClock-") + row.modelData.id
                                visible: combined || peers.length > 0
                                enabled: row.clockEditable
                                text: combined ? qsTr("Separate widgets") : qsTr("Combine here")
                                Accessible.name: combined ? qsTr("Separate date and time widgets")
                                    : qsTr("Combine at %1").arg(row.modelData.name)
                                onClicked: {
                                    if (!combined && peers.length > 1) {
                                        chooser.choose(row.modelData.id, peers);
                                        return;
                                    }
                                    if (visualFocus)
                                        root.rememberClockFocus(row.modelData.id, "placement");
                                    if (combined)
                                        root.splitClockRequested(row.modelData.id);
                                    else if (peers.length === 1)
                                        root.combineClocksRequested(row.modelData.id, peers[0].id);
                                }
                                Connections {
                                    target: root
                                    function onRestoreClockFocus(instanceId, action) {
                                        if (action === "placement" && instanceId === row.modelData.id && clockPlacement.enabled && clockPlacement.visible)
                                            clockPlacement.forceActiveFocus(Qt.TabFocusReason);
                                    }
                                }
                            }
                            ShellButton {
                                id: visibilityButton
                                objectName: "barToggleClock-" + row.modelData.id
                                visible: !!row.modelData.clockMode && (row.modelData.clockMode !== "date-time" || !row.modelData.instanceEnabled)
                                enabled: row.clockEditable
                                text: row.modelData.instanceEnabled ? qsTr("Hide") : qsTr("Show")
                                Accessible.name: row.modelData.instanceEnabled ? qsTr("Hide %1").arg(row.modelData.name)
                                    : qsTr("Show %1").arg(row.modelData.name)
                                onClicked: {
                                    if (visualFocus)
                                        root.rememberClockFocus(row.modelData.id, "visibility");
                                    root.clockVisibilityRequested(row.modelData.id, !row.modelData.instanceEnabled);
                                }
                                Connections {
                                    target: root
                                    function onRestoreClockFocus(instanceId, action) {
                                        if (action === "visibility" && instanceId === row.modelData.id && visibilityButton.enabled) {
                                            const target = visibilityButton.visible ? visibilityButton : clockPlacement;
                                            target.forceActiveFocus(Qt.TabFocusReason);
                                        }
                                    }
                                }
                            }
                        }
                        ShellComboBox {
                            id: regionSelector
                            Layout.row: 0
                            Layout.column: row.compact ? 1 : 3
                            objectName: "barWidgetRegion-" + row.modelData.id
                            Accessible.name: qsTr("Region for %1").arg(row.modelData.name)
                            model: root.regionLabels
                            implicitContentWidthPolicy: ComboBox.WidestText
                            currentIndex: root.regions.indexOf(group.modelData)
                            enabled: !!row && row.modelData.enabled && root.writable
                                && !!root.order && !root.order.protectedLayout
                            onActivated: index => {
                                const destination = root.regions[index];
                                currentIndex = Qt.binding(() => root.regions.indexOf(group.modelData));
                                if (!enabled || !destination || group.modelData === destination)
                                    return;
                                // The popup can own focus when it activates a destination.
                                root.focusAfterMove = row.modelData.id;
                                root.focusDirection = 0;
                                root.transferRequested(group.modelData, row.modelData.id, destination);
                            }
                            Connections {
                                target: root
                                function onRestoreRequested(instanceId, step) {
                                    if (step === 0 && regionSelector.enabled && row.modelData.id === instanceId)
                                        regionSelector.forceActiveFocus(Qt.TabFocusReason);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
