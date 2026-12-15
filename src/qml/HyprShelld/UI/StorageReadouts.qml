pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property SystemMonitorButton trigger
    required property bool graphs
    readonly property var storage: visible ? trigger?.reading?.storage ?? null : null
    readonly property var disks: storage?.devices ?? []
    readonly property var mounts: storage?.mounts ?? []
    readonly property var rootDrives: mounts.find(m => m.path === "/")?.drives ?? []
    readonly property string automatic: rootDrives.length === 1 && disks.some(d => d.name === rootDrives[0])
        ? rootDrives[0] : "all"
    property string temporary: ""
    readonly property string preference: trigger?.displaySettings?.storageDevice ?? "auto"
    readonly property string selection: temporary || (preference === "auto" ? automatic : preference)
    readonly property bool all: selection === "all"
    readonly property var drive: all ? storage?.all ?? null : disks.find(d => d.name === selection) ?? null
    readonly property var filesystems: all ? mounts : drive ? mounts.filter(m => m.drives.includes(selection)) : []
    readonly property var mainMount: filesystems.find(m => m.path === "/")
        ?? filesystems.reduce((largest, m) => !largest || m.total > largest.total ? m : largest, null)
    readonly property var history: graphs ? drive?.samples ?? [] : []
    readonly property real peak: history.reduce((high, row) => Math.max(high, row.read, row.write), 0)
    // Preserve the open menu and highlighted row while only the rates change.
    readonly property string inventory: JSON.stringify(disks.map(d => ({name: d.name, model: d.model})))
    readonly property var options: [{id: "all", label: qsTr("All drives")}].concat(
        JSON.parse(inventory).map(d => ({id: d.name, label: d.model ? d.name + " · " + d.model : d.name})))
    onPreferenceChanged: temporary = ""
    onVisibleChanged: if (!visible) temporary = ""
    objectName: "storageReadouts"
    spacing: 6

    function amount(bytes: real): string {
        let index = 0;
        const units = ["B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"];
        while (bytes >= 1024 && index < units.length - 1) {
            bytes /= 1024;
            ++index;
        }
        return bytes.toLocaleString(Qt.locale(), "f", index > 0 ? 1 : 0) + " " + units[index];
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
    component Rate: ColumnLayout {
        id: rate
        required property string title
        required property string metric
        required property color accent
        readonly property real speed: root.drive?.[metric] ?? -1
        Layout.fillWidth: true
        Layout.preferredWidth: 1
        Layout.minimumWidth: 0
        spacing: 2
        Caption { text: rate.title }
        Caption {
            objectName: "storage" + rate.metric
            text: rate.speed >= 0 ? qsTr("%1/s").arg(root.amount(rate.speed)) : "—"
            font.pixelSize: 15
            font.weight: Font.DemiBold
            font.features: ({"tnum": 1})
            color: ShellTheme.onSurface
            Accessible.name: rate.title + " " + text
        }
        PerformanceGraph {
            objectName: "storage" + rate.metric + "Graph"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 54
            visible: root.graphs && rate.speed >= 0
            samples: root.history
            metric: rate.metric
            maximum: Math.max(1, root.peak)
            accent: rate.accent
        }
    }

    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
    RowLayout {
        Layout.fillWidth: true
        Caption {
            Layout.fillWidth: false
            text: qsTr("Storage")
            color: ShellTheme.onSurface
            font.pixelSize: 15
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Caption {
            objectName: "driveCapacity"
            horizontalAlignment: Text.AlignRight
            text: root.drive?.sizeBytes > 0 ? qsTr("%1 capacity").arg(root.amount(root.drive.sizeBytes))
                : root.all && root.disks.length ? root.disks.length === 1 ? qsTr("1 drive") : qsTr("%1 drives").arg(root.disks.length) : ""
        }
    }
    ShellComboBox {
        id: picker
        objectName: "storagePicker"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        visible: root.disks.length > 0
        Accessible.name: qsTr("Drive for this panel")
        model: root.options
        textRole: "label"
        valueRole: "id"
        currentIndex: root.options.findIndex(d => d.id === root.selection)
        displayText: currentIndex >= 0 ? currentText : qsTr("Choose a drive")
        onActivated: index => root.temporary = root.options[index].id
    }
    Caption {
        objectName: "driveStatus"
        visible: text.length > 0
        text: !root.storage ? qsTr("Waiting for storage readings…")
            : !root.storage.diskSupported ? qsTr("Drive activity unavailable.")
            : !root.all && !root.drive ? qsTr("Selected drive %1 is unavailable.").arg(root.selection)
            : !root.disks.length ? qsTr("No drives detected.")
            : root.drive?.read === undefined ? qsTr("Measuring drive activity…") : ""
    }
    RowLayout {
        Layout.fillWidth: true
        visible: !!root.drive && root.disks.length > 0
        spacing: 16
        Rate { title: qsTr("Read"); metric: "read"; accent: ShellTheme.primary }
        Rate { title: qsTr("Write"); metric: "write"; accent: ShellTheme.companion }
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.history.length > 0
        Caption { text: qsTr("Last minute") }
        Caption {
            horizontalAlignment: Text.AlignRight
            text: qsTr("Peak %1/s").arg(root.amount(root.peak))
        }
    }
    Caption {
        objectName: "filesystemSummary"
        visible: !!root.storage && (root.all || !!root.drive) && !toggle.checked
        text: root.mainMount ? qsTr("%1 · %2 available").arg(root.mainMount.path).arg(root.amount(root.mainMount.available))
            : !root.storage?.mountsSupported ? qsTr("Filesystem readings unavailable.")
            : !root.all && root.mounts.length ? qsTr("No filesystems linked to this drive. Check All drives.")
            : qsTr("No mounted filesystems reported.")
    }
    ShellButton {
        id: toggle
        objectName: "mountToggle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 32
        visible: root.filesystems.length > 0
        onVisibleChanged: if (!visible) checked = false
        checkable: true
        text: qsTr("Mounted filesystems (%1)").arg(root.filesystems.length) + (checked ? "  ▴" : "  ▾")
        Accessible.name: qsTr("Mounted filesystems (%1)").arg(root.filesystems.length)
        Accessible.description: checked ? qsTr("Collapse filesystem details") : qsTr("Expand filesystem details")
    }
    Repeater {
        model: toggle.checked ? root.filesystems.length : 0
        delegate: ColumnLayout {
            id: cell
            required property int index
            readonly property var mount: root.filesystems[index] ?? null
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 3
            RowLayout {
                Layout.fillWidth: true
                Caption {
                    objectName: "mountPath" + cell.index
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    text: cell.mount?.path ?? ""
                }
                Caption {
                    Layout.fillWidth: false
                    text: cell.mount?.type ?? ""
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: 5
                radius: height / 2
                color: ShellTheme.outline
                Rectangle {
                    objectName: "mountUsage" + cell.index
                    height: parent.height
                    radius: parent.radius
                    width: cell.mount ? parent.width * cell.mount.used / cell.mount.total : 0
                    color: ShellTheme.companion
                }
            }
            Caption {
                objectName: "mountSpace" + cell.index
                text: cell.mount ? qsTr("%1 used of %2 · %3 available").arg(root.amount(cell.mount.used))
                    .arg(root.amount(cell.mount.total)).arg(root.amount(cell.mount.available)) : ""
            }
            Caption {
                visible: root.all || (cell.mount?.drives.length ?? 0) > 1
                text: cell.mount?.drives.join(" · ") || qsTr("Drive unknown")
            }
        }
    }
    DriveHealth {
        Layout.fillWidth: true
        visible: root.trigger?.displaySettings?.showDriveHealth === true && !!root.drive && root.disks.length > 0
        names: root.all ? root.disks.map(d => d.name) : root.drive ? [root.selection] : []
        report: root.trigger?.monitor?.driveHealth ?? null
        preferences: root.trigger?.displaySettings ?? {}
        now: root.trigger?.monitor?.time ?? 0
    }
}
