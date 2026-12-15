pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property SystemMonitorButton trigger
    readonly property var report: trigger?.reading?.vms ?? null
    readonly property var guests: report?.guests ?? []
    readonly property bool available: report?.status === "available" && guests.length > 0
    spacing: 6
    objectName: "virtualMachines"

    function memory(bytes: real): string {
        if (bytes < 0)
            return qsTr("RAM unavailable");
        if (bytes < 1073741824)
            return qsTr("%1 MiB charged").arg((bytes / 1048576).toLocaleString(Qt.locale(), "f", 0));
        return qsTr("%1 GiB charged").arg((bytes / 1073741824).toLocaleString(Qt.locale(), "f", 1));
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        font.family: ShellTheme.fontFamily
        font.pixelSize: 12
        color: ShellTheme.onSurfaceMuted
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
    }
    component Share: RowLayout {
        id: share
        required property string title
        required property real usage
        Layout.fillWidth: true
        Caption {
            text: share.title
            font.pixelSize: 14
            color: ShellTheme.onSurface
            maximumLineCount: 1
            elide: Text.ElideRight
        }
        Caption {
            Layout.fillWidth: false
            text: root.trigger?.percentage(share.usage) ?? ""
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
        }
    }

    MonitorSectionHeader {
        id: header
        objectName: "virtualMachinesToggle"
        trigger: root.trigger
        section: "virtualMachines"
        text: qsTr("Virtual machines")
        detail: root.report?.status === "available" ? String(root.guests.length) : ""
    }
    Caption {
        objectName: "vmStatus"
        visible: header.checked
        text: {
            if (root.report?.status === "unsupported")
                return qsTr("Update hyprhwmon for virtual machine monitoring.");
            if (root.report?.status === "unavailable")
                return qsTr("No readable virtual machine counters on this host.");
            if (root.report?.status !== "available")
                return qsTr("Waiting for virtual machine readings…");
            return root.available ? qsTr("Share of total CPU · RAM charged on this host")
                                  : qsTr("No running libvirt/QEMU machines detected.");
        }
    }
    Share {
        objectName: "vmHost"
        visible: header.checked && root.available
        title: qsTr("Host excluding listed VMs")
        usage: root.report?.hostCpuPercent ?? -1
    }
    Repeater {
        model: header.checked && root.available ? root.guests.length : 0
        delegate: ColumnLayout {
            id: guest
            required property int index
            readonly property var row: root.guests[index] ?? null
            Layout.fillWidth: true
            spacing: 2
            Share {
                objectName: "vmShare" + guest.index
                title: guest.row?.name ?? ""
                usage: guest.row?.cpuPercent ?? -1
            }
            Caption {
                objectName: "vmDetail" + guest.index
                text: {
                    const row = guest.row;
                    const ram = root.memory(row?.memoryBytes ?? -1);
                    if (!row?.vcpus)
                        return ram;
                    const count = row.vcpus === 1 ? qsTr("1 vCPU") : qsTr("%1 vCPUs").arg(row.vcpus);
                    return row.vcpuPercent >= 0
                        ? qsTr("%1 · %2 busy · %3").arg(count).arg(root.trigger.percentage(row.vcpuPercent)).arg(ram)
                        : qsTr("%1 · %2").arg(count).arg(ram);
                }
            }
        }
    }
}
