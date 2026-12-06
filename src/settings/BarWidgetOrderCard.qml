pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "BarWidgetOrder.js" as WidgetOrder

Frame {
    id: root

    required property var order
    required property bool writable
    signal moveRequested(string region, string instanceId, int step)
    property string focusAfterMove: ""
    property int focusDirection: 0

    signal restoreRequested(string instanceId, int step)
    function restoreMoveFocus() {
        if (focusAfterMove && writable && visible) {
            restoreRequested(focusAfterMove, focusDirection);
            focusAfterMove = "";
        }
    }
    onOrderChanged: Qt.callLater(restoreMoveFocus)
    onWritableChanged: { if (writable) Qt.callLater(restoreMoveFocus); }
    onVisibleChanged: { if (!visible) focusAfterMove = ""; }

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
            model: root.order ? ["start", "center", "end"] : []
            delegate: ColumnLayout {
                id: group
                required property string modelData
                readonly property var rows: root.order?.[modelData] || []
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.topMargin: 6
                    text: group.modelData === "start" ? qsTr("Start")
                        : group.modelData === "center" ? qsTr("Center") : qsTr("End")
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
                    delegate: RowLayout {
                        id: row
                        required property var modelData
                        required property int index
                        Layout.fillWidth: true

                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            textFormat: Text.PlainText
                            text: row.modelData.enabled ? row.modelData.name
                                : row.modelData.available ? qsTr("%1 (disabled)").arg(row.modelData.name)
                                : qsTr("%1 (unavailable)").arg(row.modelData.name)
                            elide: Text.ElideRight
                        }
                        Repeater {
                            model: [-1, 1]
                            delegate: Button {
                                id: moveButton
                                required property int modelData
                                objectName: (modelData < 0 ? "barWidgetEarlier-" : "barWidgetLater-") + row.modelData.id
                                text: modelData < 0 ? qsTr("Earlier") : qsTr("Later")
                                Accessible.name: modelData < 0 ? qsTr("Move %1 earlier").arg(row.modelData.name)
                                    : qsTr("Move %1 later").arg(row.modelData.name)
                                enabled: !!row && !!group && root.writable && !!root.order && !root.order.protectedLayout
                                    && WidgetOrder.neighbor(group.rows, row.index, modelData) >= 0
                                Connections {
                                    target: root
                                    function onRestoreRequested(instanceId, step) {
                                        if (!moveButton.enabled || row.modelData.id !== instanceId)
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
                    }
                }
            }
        }
    }
}
