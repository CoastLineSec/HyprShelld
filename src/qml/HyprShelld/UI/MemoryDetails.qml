pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var details
    visible: !!details
    onVisibleChanged: if (!visible) toggle.checked = false
    spacing: 8

    function amount(kib: real): string {
        if (kib >= 1048576)
            return qsTr("%1 GiB").arg((kib / 1048576).toLocaleString(Qt.locale(), "f", 1));
        if (kib >= 1024)
            return qsTr("%1 MiB").arg((kib / 1024).toLocaleString(Qt.locale(), "f", 0));
        return qsTr("%1 KiB").arg(kib.toLocaleString(Qt.locale(), "f", 0));
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 12
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    component Value: Caption {
        color: ShellTheme.onSurface
        font.weight: Font.DemiBold
        font.pixelSize: 14
        font.features: ({"tnum": 1})
    }
    component Counter: ColumnLayout {
        id: counter
        required property string title
        required property string field
        readonly property real kib: root.details?.[field] ?? -1
        visible: kib >= 0
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.minimumWidth: 0
        spacing: 1
        Caption { text: counter.title }
        Value {
            objectName: counter.field
            text: counter.visible ? root.amount(counter.kib) : ""
            Accessible.name: counter.title + " " + text
        }
    }
    component PressureRow: RowLayout {
        id: row
        required property string title
        property var values: null
        Layout.fillWidth: true
        spacing: 4
        Caption {
            Layout.preferredWidth: 1
            text: row.title
        }
        Repeater {
            model: 3
            delegate: Caption {
                required property int index
                Layout.preferredWidth: 1
                horizontalAlignment: Text.AlignRight
                color: row.values ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                font.features: ({"tnum": 1})
                text: row.values ? qsTr("%1%").arg(row.values[index].toLocaleString(Qt.locale(), "f", 2))
                                 : [qsTr("10 s"), qsTr("1 min"), qsTr("5 min")][index]
            }
        }
    }

    ShellButton {
        id: toggle
        objectName: "memoryToggle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 32
        checkable: true
        text: qsTr("Memory details") + (checked ? "  ▴" : "  ▾")
        Accessible.name: qsTr("Memory details")
        Accessible.description: checked ? qsTr("Collapse memory details") : qsTr("Expand memory details")
    }

    Loader {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        active: root.visible && toggle.checked
        visible: active
        sourceComponent: ColumnLayout {
            spacing: 8
            GridLayout {
                Layout.fillWidth: true
                columns: width >= 270 ? 3 : 2
                columnSpacing: 8
                rowSpacing: 6
                Counter { title: qsTr("Available"); field: "availableKiB" }
                Counter { title: qsTr("Free"); field: "freeKiB" }
                Counter { title: qsTr("Cached"); field: "cachedKiB" }
                Counter { title: qsTr("Shared"); field: "sharedKiB" }
                Counter { title: qsTr("Buffers"); field: "buffersKiB" }
                Counter { title: qsTr("Reclaimable"); field: "reclaimableKiB" }
            }
            Caption {
                visible: root.details?.cachedKiB !== undefined && root.details?.availableKiB !== undefined
                text: qsTr("Available includes free RAM and cache Linux can reclaim.")
            }
            ColumnLayout {
                id: swap
                readonly property real total: root.details?.swapTotalKiB ?? -1
                Layout.fillWidth: true
                visible: total >= 0
                spacing: 4
                RowLayout {
                    Layout.fillWidth: true
                    Value { Layout.fillWidth: false; text: qsTr("Swap") }
                    Caption {
                        objectName: "swapUsage"
                        horizontalAlignment: Text.AlignRight
                        text: swap.total > 0 ? qsTr("%1 of %2").arg(root.amount(root.details.swapUsedKiB)).arg(root.amount(swap.total))
                                             : qsTr("No swap configured")
                    }
                    Value {
                        Layout.fillWidth: false
                        visible: swap.total > 0
                        text: qsTr("%1%").arg((root.details?.swapPercent ?? 0).toLocaleString(Qt.locale(), "f", 1))
                    }
                }
                Rectangle {
                    Layout.fillWidth: true
                    visible: swap.total > 0
                    implicitHeight: 5
                    radius: height / 2
                    color: ShellTheme.outline
                    Rectangle {
                        objectName: "swapFill"
                        width: parent.width * (root.details?.swapPercent ?? 0) / 100
                        height: parent.height
                        radius: parent.radius
                        color: ShellTheme.companion
                    }
                }
            }
            ColumnLayout {
                objectName: "memoryPressure"
                Layout.fillWidth: true
                visible: !!root.details?.some || !!root.details?.full
                spacing: 4
                Value { text: qsTr("Memory pressure"); Accessible.role: Accessible.Heading }
                PressureRow { title: "" }
                PressureRow { title: qsTr("Some"); values: root.details?.some ?? null; visible: !!values }
                PressureRow { title: qsTr("Full"); values: root.details?.full ?? null; visible: !!values }
                Caption { text: qsTr("Time spent waiting for memory by at least one task (Some) or all active tasks (Full).") }
            }
        }
    }
}
