pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property SystemMonitorButton trigger
    readonly property bool expanded: visible && !!trigger?.applicationsExpanded
    readonly property var report: expanded ? trigger?.monitor?.applications ?? null : null
    readonly property var windows: expanded ? trigger?.applicationWindows ?? [] : []
    readonly property int limit: Number(trigger?.displaySettings?.applicationLimit ?? "5")
    property string temporarySort: ""
    readonly property bool byMemory: (temporarySort || trigger?.displaySettings?.applicationSort) === "memory"
    property var pending: null
    readonly property var ranked: rank(windows, report?.owners, byMemory)
    readonly property bool validTarget: !!pending && !!trigger?.canCloseApplications
        && ranked.some(app => app.canClose && app.signature === pending.signature)
    objectName: "topApplications"
    spacing: 6

    onVisibleChanged: if (!visible && trigger) trigger.applicationsExpanded = false
    onExpandedChanged: if (!expanded) {
        pending = null;
        temporarySort = "";
    }
    onTriggerChanged: pending = null

    // Charge a PID only once even if it owns multiple windows. A shared
    // process with conflicting app identities has no safe group to close.
    function rank(targets, owners, memory) {
        if (!owners)
            return [];
        const groups = new Map();
        const assigned = new Map();
        for (const target of targets) {
            const previous = assigned.get(target.pid);
            if (previous && previous.key !== target.key) {
                previous.canClose = false;
                continue;
            }
            if (!groups.has(target.key))
                groups.set(target.key, {key: target.key, name: target.name, icon: target.icon,
                    windows: [], identities: [], canClose: true, count: 0, cpu: 0, rssKiB: 0});
            const app = groups.get(target.key);
            const owner = owners[String(target.pid)];
            app.windows.push(target);
            if (!owner || !target.stableId)
                app.canClose = false;
            if (!owner)
                continue;
            app.identities.push(JSON.stringify([target.stableId, target.address, target.pid, owner.start]));
            if (previous)
                continue;
            assigned.set(target.pid, app);
            app.count += owner.count;
            app.rssKiB += owner.rssKiB;
            app.cpu = owner.cpu === undefined || app.cpu < 0 ? -1 : app.cpu + owner.cpu;
        }
        const rows = Array.from(groups.values()).filter(app => app.count > 0);
        for (const app of rows)
            app.signature = JSON.stringify([app.key, app.identities.sort()]);
        return rows.sort((a, b) => (memory ? b.rssKiB - a.rssKiB : b.cpu - a.cpu)
            || b.rssKiB - a.rssKiB || a.name.localeCompare(b.name) || a.key.localeCompare(b.key));
    }

    function amount(kib: real): string {
        const gib = kib >= 1048576;
        return (gib ? qsTr("%1 GiB") : qsTr("%1 MiB"))
            .arg((kib / (gib ? 1048576 : 1024)).toLocaleString(Qt.locale(), "f", gib ? 1 : 0));
    }

    component Caption: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
        font.family: ShellTheme.fontFamily
        font.pixelSize: 12
        wrapMode: Text.Wrap
    }
    ShellButton {
        objectName: "applicationToggle"
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: 32
        checked: root.expanded
        text: qsTr("Top Applications") + (checked ? "  ▴" : "  ▾")
        Accessible.name: qsTr("Top Applications")
        Accessible.description: checked ? qsTr("Collapse application usage") : qsTr("Expand application usage")
        onClicked: root.trigger.applicationsExpanded = !root.expanded
    }
    Caption {
        objectName: "applicationStatus"
        visible: root.expanded && !root.pending && !root.ranked.length
        text: !root.trigger?.applicationSourceReady ? qsTr("Waiting for Hyprland windows…")
            : !root.windows.length ? qsTr("No open applications.")
            : root.report?.status === "unsupported" ? qsTr("Update hyprhwmon to view application usage.")
            : root.report?.status === "limit" ? qsTr("Too many window owners to measure.")
            : root.report?.status === "unavailable" ? qsTr("Application usage unavailable. Retrying…")
            : root.report?.status === "available" ? qsTr("No measurable applications.")
            : qsTr("Measuring application usage…")
    }
    RowLayout {
        visible: root.expanded && !root.pending && root.ranked.length > 0
        Layout.fillWidth: true
        spacing: 6
        ShellButton {
            objectName: "sortApplicationsCpu"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.preferredHeight: 32
            text: qsTr("CPU")
            checked: !root.byMemory
            onClicked: root.temporarySort = "cpu"
        }
        ShellButton {
            objectName: "sortApplicationsMemory"
            Layout.fillWidth: true
            Layout.preferredWidth: 1
            Layout.preferredHeight: 32
            text: qsTr("Memory")
            checked: root.byMemory
            onClicked: root.temporarySort = "memory"
        }
    }
    Repeater {
        model: root.expanded && !root.pending ? Math.min(root.limit, root.ranked.length) : 0
        delegate: RowLayout {
            id: row
            required property int index
            readonly property var app: root.ranked[index] ?? null
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 42
            spacing: 8
            Item {
                Layout.preferredWidth: 28
                Layout.preferredHeight: 28
                Image {
                    id: artwork
                    anchors.fill: parent
                    source: row.app?.icon ?? ""
                    sourceSize: Qt.size(32, 32)
                    fillMode: Image.PreserveAspectFit
                }
                Rectangle {
                    anchors.fill: parent
                    visible: artwork.status !== Image.Ready
                    radius: ControlMetrics.radius(height)
                    color: ShellTheme.primaryContainer
                    Text {
                        anchors.centerIn: parent
                        text: Array.from(row.app?.name ?? "")[0]?.toUpperCase() ?? ""
                        textFormat: Text.PlainText
                        font.family: ShellTheme.fontFamily
                        font.pixelSize: 15
                        color: ShellTheme.primaryContainerForeground
                        Accessible.ignored: true
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Caption {
                    objectName: "applicationName" + row.index
                    text: row.app?.name ?? ""
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    wrapMode: Text.NoWrap
                    elide: Text.ElideRight
                }
                Caption {
                    objectName: "applicationProcesses" + row.index
                    text: row.app?.count === 1 ? qsTr("1 process") : qsTr("%1 processes").arg(row.app?.count ?? 0)
                }
            }
            ColumnLayout {
                Layout.preferredWidth: 78
                spacing: 2
                Caption {
                    objectName: "applicationCpu" + row.index
                    horizontalAlignment: Text.AlignRight
                    color: root.byMemory ? ShellTheme.onSurfaceMuted : ShellTheme.primary
                    font.features: ({"tnum": 1})
                    text: row.app?.cpu >= 0 ? qsTr("%1%").arg(row.app.cpu.toLocaleString(Qt.locale(), "f", 1)) : "—"
                    Accessible.name: qsTr("CPU %1").arg(text)
                }
                Caption {
                    objectName: "applicationMemory" + row.index
                    horizontalAlignment: Text.AlignRight
                    color: root.byMemory ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                    font.features: ({"tnum": 1})
                    text: root.amount(row.app?.rssKiB ?? 0)
                    Accessible.name: qsTr("Memory %1").arg(text)
                }
            }
            ShellButton {
                objectName: "applicationClose" + row.index
                Layout.preferredWidth: 66
                Layout.preferredHeight: 32
                enabled: !!row.app?.canClose && !!root.trigger?.canCloseApplications
                text: qsTr("Close")
                Accessible.name: qsTr("Close %1").arg(row.app?.name ?? "")
                property var pressedApp: null
                onPressed: pressedApp = row.app
                onCanceled: pressedApp = null
                onClicked: {
                    if (pressedApp && pressedApp.signature === row.app?.signature)
                        root.pending = pressedApp;
                }
            }
        }
    }
    ColumnLayout {
        Layout.fillWidth: true
        visible: root.expanded && !!root.pending
        spacing: 6
        Caption {
            objectName: "applicationConfirmTitle"
            text: qsTr("Close %1?").arg(root.pending?.name ?? "")
            color: ShellTheme.onSurface
            font.weight: Font.DemiBold
            font.pixelSize: 14
        }
        Caption {
            objectName: "applicationConfirmMessage"
            text: !root.validTarget ? qsTr("The application changed or is unavailable. Cancel and select it again.")
                : root.pending?.windows.length === 1 ? qsTr("Ask the application to close its window. It may prompt you to save your work.")
                : qsTr("Ask the application to close all %1 windows. It may prompt you to save your work.")
                    .arg(root.pending?.windows.length ?? 0)
        }
        RowLayout {
            Layout.fillWidth: true
            ShellButton {
                objectName: "applicationCancel"
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                text: qsTr("Cancel")
                onClicked: root.pending = null
            }
            ShellButton {
                objectName: "applicationConfirm"
                Layout.fillWidth: true
                Layout.preferredHeight: 32
                enabled: root.validTarget
                text: qsTr("Close")
                onClicked: {
                    if (root.validTarget)
                        root.trigger.closeApplicationRequested(root.pending.windows);
                    root.pending = null;
                }
            }
        }
    }
}
