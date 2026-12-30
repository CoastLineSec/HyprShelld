pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "DisplayGeometry.js" as Geometry
import "DisplaySnapping.js" as Snapping

Control {
    id: root

    property var outputs: []
    property var savedOutputs: []
    property var topology: []
    property var desktop: null
    property string selectedId: ""
    property bool interactive: true
    property bool snapEnabled: true
    readonly property var wallpaper: desktop?.wallpaper ?? null
    readonly property color accent: ControlMetrics.highContrast ? title : desktop?.primary ?? ShellTheme.primary
    readonly property color plate: desktop?.colorFor(ShellTheme.effectiveMode, "canvas") ?? palette.base
    readonly property color title: desktop?.colorFor(ShellTheme.effectiveMode, "onSurface") ?? palette.text
    readonly property color subtitle: ControlMetrics.highContrast ? title
        : desktop?.colorFor(ShellTheme.effectiveMode, "onSurfaceMuted") ?? palette.placeholderText

    readonly property var entries: Geometry.project(outputs, topology, savedOutputs)
    readonly property var independent: entries.filter(Geometry.independent)
    readonly property var selected: entries.find(e => e.id === selectedId) ?? null
    readonly property var layout: Geometry.fit(entries, scene.width, scene.height)
    readonly property bool dragging: candidate !== null
    property var grab: null
    property var candidate: null
    property string rejection: ""

    signal outputSelected(string id)
    signal positionRequested(string id, int x, int y)

    function screenX(x) {
        return layout.left + (x - layout.minimumX) * layout.scale;
    }

    function screenY(y) {
        return layout.top + (y - layout.minimumY) * layout.scale;
    }

    function cancelDrag() {
        grab = null;
        candidate = null;
    }

    function startDrag(px, py) {
        const hits = independent.filter(e => px >= screenX(e.x) && py >= screenY(e.y)
            && px < screenX(e.x + e.width) && py < screenY(e.y + e.height));
        const hit = hits.find(e => e.id === selectedId) ?? hits.pop();
        if (!hit)
            return;
        outputSelected(hit.id);
        forceActiveFocus(Qt.MouseFocusReason);
        rejection = "";
        // Track the pointer in the stationary canvas, never in a moving tile.
        grab = {entry: hit, px, py, scale: layout.scale, others: independent.filter(e => e.id !== hit.id)};
    }

    function moveDrag(px, py, bypass) {
        if (!grab)
            return;
        const dx = px - grab.px;
        const dy = py - grab.py;
        if (!dragging && Math.hypot(dx, dy) < 5)
            return;
        const e = grab.entry;
        const raw = {x: e.x + dx / grab.scale, y: e.y + dy / grab.scale,
            width: e.width, height: e.height};
        candidate = Snapping.solve(raw, grab.others, grab.scale, candidate, bypass || !snapEnabled);
    }

    function problem(point) {
        if (point.overlaps)
            return qsTr("Displays overlap");
        if (point.cornerOnly)
            return qsTr("Only corners touch");
        if (Math.max(Math.abs(point.x), Math.abs(point.y)) > 1000000)
            return qsTr("Outside the position range");
        return "";
    }

    function finishDrag(px, py, bypass) {
        moveDrag(px, py, bypass);
        const point = candidate;
        const e = grab?.entry;
        cancelDrag();
        if (!e || !point || !interactive || (point.x === e.x && point.y === e.y))
            return;
        rejection = problem(point);
        if (!rejection)
            positionRequested(e.id, point.x, point.y);
    }

    onOutputsChanged: {
        cancelDrag();
        rejection = "";
    }
    onWidthChanged: cancelDrag()
    onHeightChanged: cancelDrag()
    onInteractiveChanged: cancelDrag()
    onVisibleChanged: cancelDrag()
    onActiveFocusChanged: if (!activeFocus) cancelDrag()
    onSelectedIdChanged: {
        cancelDrag();
        rejection = "";
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Escape && grab) {
            cancelDrag();
            event.accepted = true;
            return;
        }
        if (event.key === Qt.Key_Shift && dragging) {
            moveDrag(pointer.mouseX, pointer.mouseY, true);
            event.accepted = true;
            return;
        }
        if (!interactive || grab || !selected || !Geometry.independent(selected) || event.modifiers)
            return;
        const dx = Number(event.key === Qt.Key_Right) - Number(event.key === Qt.Key_Left);
        const dy = Number(event.key === Qt.Key_Down) - Number(event.key === Qt.Key_Up);
        if (dx || dy) {
            event.accepted = true;
            positionRequested(selected.id, selected.x + dx, selected.y + dy);
        }
    }
    Keys.onReleased: event => {
        if (event.key === Qt.Key_Shift && dragging)
            moveDrag(pointer.mouseX, pointer.mouseY, false);
    }

    function assignmentKey(entry) {
        const connector = entry.mirrored ? entry.mirror : entry.selector;
        return Object.prototype.hasOwnProperty.call(wallpaper?.settings?.outputs ?? {}, connector) ? connector : "";
    }

    // Keep the bounded image readers independent of tile positions and sizes.
    // Mirrored and default assignments share their source even while dragging.
    readonly property var otherKeys: {
        const keys = [];
        if (wallpaper?.managed) {
            for (const entry of layout.entries) {
                const key = assignmentKey(entry);
                if (entry.enabled && key !== wallpaper.key && !keys.includes(key))
                    keys.push(key);
            }
        }
        return keys;
    }
    Instantiator {
        id: readers
        model: root.otherKeys.length
        delegate: DesktopWallpaper {
            required property int index
            configuration: root.wallpaper?.configuration ?? null
            runtime: root.wallpaper?.runtime ?? null
            draft: root.wallpaper?.draft ?? null
            connector: root.otherKeys[index] ?? ""
            active: root.visible && !!root.wallpaper?.active
        }
    }

    function wallpaperFor(entry) {
        if (!entry.enabled || !wallpaper?.managed)
            return null;
        const key = assignmentKey(entry);
        if (key === wallpaper.key)
            return wallpaper;
        const index = otherKeys.indexOf(key);
        return index >= 0 && index < readers.count ? readers.objectAt(index) : null;
    }

    implicitHeight: 310
    padding: 0
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Display arrangement")
    Accessible.description: positionStatus.text

    background: Rectangle {
        radius: 16
        color: ControlMetrics.highContrast ? root.plate : Qt.tint(root.plate, Qt.alpha(root.accent, 0.045))
        border.width: root.visualFocus ? ControlMetrics.focusWidth : 1
        border.color: root.visualFocus ? ControlMetrics.focusColor : ShellTheme.shellBorder
    }

    contentItem: Item {
        Item {
            id: scene
            width: parent.width
            height: parent.height - 46
            clip: true

            Repeater {
                model: root.entries
                delegate: Rectangle {
                    id: tile

                    required property var modelData
                    readonly property bool selected: modelData.id === root.selectedId
                    readonly property var point: selected && root.dragging ? root.candidate : modelData
                    readonly property bool compact: width < 100 || height < 76
                    readonly property bool invalid: point !== modelData && !!root.problem(point)
                    visible: modelData.enabled && !modelData.mirrored
                    x: root.screenX(point.x)
                    y: root.screenY(point.y)
                    z: selected ? 2 : 1
                    width: modelData.width * root.layout.scale
                    height: modelData.height * root.layout.scale
                    radius: Math.min(12, width / 6, height / 6)
                    color: Qt.tint(root.plate, Qt.alpha(root.accent, selected ? 0.17 : 0.055))
                    border.width: selected ? 3 : 1
                    border.color: invalid ? ShellTheme.error : selected ? root.accent : root.subtitle

                    DesktopBackdrop {
                        id: backdrop
                        objectName: "displayBackdrop-" + tile.modelData.selector
                        anchors.fill: parent
                        anchors.margins: Math.min(4, tile.width / 2, tile.height / 2)
                        wallpaper: root.wallpaperFor(tile.modelData)
                        displayWidth: tile.modelData.width
                        displayHeight: tile.modelData.height
                        visible: status === Image.Ready && tile.width > 12 && tile.height > 12
                    }

                    Rectangle {
                        anchors.centerIn: parent
                        width: labels.width + 10
                        height: labels.height + 6
                        radius: 6
                        color: root.plate
                        visible: backdrop.visible && labels.visible
                    }

                    Column {
                        id: labels
                        anchors.centerIn: parent
                        width: Math.max(0, Math.min(206, parent.width - 20))
                        spacing: 3
                        visible: parent.width >= 36 && parent.height >= 30

                        Label {
                            width: parent.width
                            text: tile.compact ? String(tile.modelData.number)
                                : qsTr("%1  ·  %2").arg(tile.modelData.number).arg(tile.modelData.selector)
                            textFormat: Text.PlainText
                            color: root.title
                            font.family: root.desktop?.fontFamily ?? ShellTheme.fontFamily
                            font.pixelSize: tile.compact ? 15 : 16
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                        }

                        Label {
                            width: parent.width
                            visible: !tile.compact
                            text: qsTr("%1 × %2").arg(tile.modelData.width).arg(tile.modelData.height)
                            color: root.title
                            font.pixelSize: 12
                            horizontalAlignment: Text.AlignHCenter
                        }
                    }
                }
            }

            Repeater {
                model: [root.candidate?.xGuide ?? null, root.candidate?.yGuide ?? null]
                delegate: Rectangle {
                    required property int index
                    required property var modelData
                    objectName: index === 0 ? "verticalGuide" : "horizontalGuide"
                    z: 3
                    visible: modelData !== null
                    color: root.accent
                    x: index === 0 ? Math.round(root.screenX(modelData ?? 0)) - 1 : 8
                    y: index === 1 ? Math.round(root.screenY(modelData ?? 0)) - 1 : 8
                    width: index === 0 ? 2 : scene.width - 16
                    height: index === 1 ? 2 : scene.height - 16
                }
            }

            MouseArea {
                id: pointer
                anchors.fill: parent
                z: 4
                enabled: root.interactive
                preventStealing: true
                cursorShape: root.grab ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                onPressed: mouse => root.startDrag(mouse.x, mouse.y)
                onPositionChanged: mouse => root.moveDrag(mouse.x, mouse.y, !!(mouse.modifiers & Qt.ShiftModifier))
                onReleased: mouse => root.finishDrag(mouse.x, mouse.y, !!(mouse.modifiers & Qt.ShiftModifier))
                onCanceled: root.cancelDrag()
            }
        }

        Label {
            id: positionStatus
            objectName: "displayPositionStatus"
            readonly property var point: root.candidate ?? root.selected
            readonly property string issue: root.candidate ? root.problem(root.candidate) : root.rejection
            anchors.horizontalCenter: parent.horizontalCenter
            y: scene.height + (parent.height - scene.height - height) / 2
            width: parent.width - 24
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: root.title
            text: {
                if (!point || !root.selected)
                    return qsTr("No connected displays were reported");
                if (!root.selected.enabled)
                    return qsTr("%1 is disabled").arg(point.selector);
                if (root.selected.mirrored)
                    return qsTr("%1 mirrors %2").arg(point.selector).arg(point.mirror);
                const coordinates = qsTr("%1   ·   X %2   Y %3").arg(root.selected.selector).arg(point.x).arg(point.y);
                if (issue)
                    return coordinates + "   ·   " + issue;
                if (root.dragging)
                    return coordinates + "   ·   " + qsTr("Esc cancels");
                return coordinates + (point.estimated ? "   ·   " + qsTr("Estimated")
                    : point.automatic ? "   ·   " + qsTr("Automatic") : "");
            }
        }
    }
}
