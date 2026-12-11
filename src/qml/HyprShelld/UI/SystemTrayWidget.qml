pragma ComponentBehavior: Bound

import QtQuick
import "TrayOrder.js" as Order

Item {
    id: root

    required property var items
    property var client
    property var iconResolver
    property var preferences: ({})
    property var organizer: null
    property string edge: "top"
    property bool interactive: true
    property bool keyboardNavigationEnabled: false
    property Item selectedTrigger
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property int cell: 24 + (preferences.iconSpacing ?? 8)
    readonly property int maximumIcons: preferences.visibleLimit || 10
    readonly property var order: Array.from(preferences.order || [])
    readonly property var hidden: Array.from(preferences.hidden || [])
    readonly property var ordered: Order.ordered(items, order)
    readonly property var appIds: Order.ids(ordered).filter(id => validId(id))
    readonly property var eligible: ordered.filter(row => !hidden.includes(row.id))
    readonly property bool manualOverflow: eligible.length < items.length
    readonly property bool inlineMode: preferences.expansion === "inline"
    readonly property bool canEdit: interactive && !!organizer?.available
        && organizer.trayPreferencesSupported && !organizer.busy
    property bool expanded: false
    readonly property int preferredLength: cell * (expanded ? items.length + 1
        : Math.min(eligible.length, maximumIcons) + (manualOverflow || eligible.length > maximumIcons ? 1 : 0))
    readonly property real length: vertical ? height : width
    readonly property int capacity: Math.max(1, Math.floor(length / cell))
    readonly property bool overflowing: expanded || manualOverflow || eligible.length > Math.min(capacity, maximumIcons)
    readonly property int directCount: expanded ? items.length
        : Math.min(eligible.length, maximumIcons, capacity - (overflowing ? 1 : 0))
    readonly property var directItems: expanded ? ordered : eligible.slice(0, directCount)
    readonly property var overflowItems: {
        if (!overflowing || expanded)
            return [];
        const shown = new Set(directItems.map(row => row.token));
        return ordered.filter(row => !shown.has(row.token));
    }

    signal panelRequested(Item trigger)
    signal activated(Item trigger)

    objectName: "systemTrayWidget"
    implicitWidth: vertical ? cell : preferredLength
    implicitHeight: vertical ? preferredLength : cell
    visible: width > 0 && height > 0 && items.length > 0
    enabled: interactive
    clip: true

    function validId(id: string): bool {
        return !!organizer && organizer.isValidTrayId(id);
    }

    function edit(token: string, action: string): bool {
        const entry = ordered.find(row => row.token === token);
        if (!canEdit || !entry || !validId(entry.id))
            return false;
        const id = entry.id;
        const index = appIds.indexOf(id);
        let nextHidden = hidden.filter(value => value !== id);
        let nextOrder = order;
        if (action === "hide") {
            nextHidden.push(id);
        } else if (action === "first") {
            nextOrder = [id].concat(order.filter(value => value !== id));
        } else if (action === "earlier" || action === "later") {
            const target = appIds[index + (action === "later" ? 1 : -1)];
            nextOrder = Order.move(appIds, order, id, target);
            nextHidden = hidden;
        } else if (action !== "show") {
            return false;
        }
        if (!nextOrder)
            return false;
        organizer.setTrayOrganization(nextOrder, nextHidden, order, hidden);
        return true;
    }

    // Snapshot the slots at grab time. A restart, lock, geometry change or
    // concurrent edit cancels the drop instead of reinterpreting its indices.
    property var drag: null
    property int dropIndex: -1
    property real displacement: 0
    function beginDrag(token: string, inPanel: bool, step: real) {
        const rows = inPanel ? overflowItems : directItems;
        const index = rows.findIndex(row => row.token === token);
        if (!canEdit || index < 0 || !validId(rows[index].id))
            return;
        drag = { token, inPanel, step, index, order, hidden, ids: appIds,
            slots: rows.map(row => ({token: row.token, id: row.id})) };
        dropIndex = index;
        displacement = 0;
    }

    function shiftDrag(token: string, delta: real) {
        if (token !== drag?.token)
            return;
        displacement = Math.max(-drag.index * drag.step,
            Math.min((drag.slots.length - drag.index - 1) * drag.step, delta));
        dropIndex = drag.index + Math.round(displacement / drag.step);
    }

    function offset(token: string): real {
        if (!drag)
            return 0;
        if (token === drag.token)
            return displacement;
        const index = drag.slots.findIndex(row => row.token === token);
        if (index < 0)
            return 0;
        if (index > drag.index && index <= dropIndex)
            return -drag.step;
        if (index < drag.index && index >= dropIndex)
            return drag.step;
        return 0;
    }

    function finishDrag(token: string, commit: bool) {
        const start = drag;
        if (!start || token !== start.token)
            return;
        drag = null;
        const rows = start.inPanel ? overflowItems : directItems;
        if (!commit || !canEdit || start.index === dropIndex || start.slots.length !== rows.length
                || !rows.every((row, i) => row.token === start.slots[i].token && row.id === start.slots[i].id))
            return;
        const next = Order.move(start.ids, start.order, rows[start.index].id, rows[dropIndex].id);
        if (next)
            organizer.setTrayOrganization(next, start.hidden, start.order, start.hidden);
    }

    property string revealToken: ""
    function toggleExpansion() {
        if (!inlineMode || more.selected) {
            panelRequested(more);
            return;
        }
        revealToken = expanded ? "" : overflowItems[0]?.token || "";
        expanded = !expanded;
        if (expanded) {
            activated(more);
            fitInline.restart();
        }
    }
    // A region can be too narrow even for the chevron and a single icon.
    // Let BarWidgetRegion finish layout before falling back to the popup.
    Timer {
        id: fitInline
        interval: 1
        onTriggered: {
            if (!root.expanded || !root.interactive || !root.visible)
                return;
            if (root.capacity < 2) {
                root.expanded = false;
                root.panelRequested(more);
                return;
            }
            // If the bar could not grow, reveal the first overflow icon
            // instead of leaving the same icons in view.
            const index = root.directItems.findIndex(row => row.token === root.revealToken);
            const offset = Math.max(0, (index + 2 - root.capacity) * root.cell);
            if (root.vertical)
                strip.contentY = offset;
            else
                strip.contentX = offset;
            root.revealToken = "";
        }
    }
    onLengthChanged: {
        drag = null;
        if (expanded)
            fitInline.restart();
    }
    onExpandedChanged: {
        strip.contentX = 0;
        strip.contentY = 0;
    }
    onVisibleChanged: { if (!visible) expanded = false; }
    onInteractiveChanged: { if (!interactive) expanded = false; }
    onCanEditChanged: { if (!canEdit) drag = null; }
    onEdgeChanged: { expanded = false; drag = null; }
    onPreferencesChanged: drag = null
    onInlineModeChanged: { if (!inlineMode) expanded = false; }

    component Cell: TrayButton {
        id: button
        required property int position
        x: root.vertical ? 0 : position * root.cell
        y: root.vertical ? position * root.cell : 0
        width: root.vertical ? root.width : Math.min(root.cell, root.width)
        height: root.vertical ? Math.min(root.cell, root.height) : root.height
        edge: root.edge
        tray: root
        client: root.client
        iconResolver: root.iconResolver
        focusPolicy: root.keyboardNavigationEnabled ? Qt.StrongFocus : Qt.NoFocus
        selected: root.selectedTrigger === button
        onPanelRequested: root.panelRequested(button)
        onActivated: root.activated(button)
    }

    Cell {
        id: more
        position: 0
        visible: root.overflowing
        entry: null
        overflow: true
        overflowItems: root.overflowItems
        onExpansionRequested: root.toggleExpansion()
    }
    Flickable {
        id: strip
        objectName: "trayInlineStrip"
        readonly property int inset: root.overflowing ? root.cell : 0
        x: root.vertical ? 0 : inset
        y: root.vertical ? inset : 0
        width: Math.max(0, root.width - x)
        height: Math.max(0, root.height - y)
        contentWidth: root.vertical ? width : root.directCount * root.cell
        contentHeight: root.vertical ? root.directCount * root.cell : height
        boundsBehavior: Flickable.StopAtBounds
        interactive: root.expanded && !root.drag
        acceptedButtons: Qt.NoButton
        visible: width > 0 && height > 0
        clip: true
        WheelHandler {
            enabled: root.expanded && !root.vertical && strip.contentWidth > strip.width
            onWheel: event => {
                const delta = event.pixelDelta.y || event.angleDelta.y / 120 * root.cell;
                strip.contentX = Math.max(0, Math.min(strip.contentWidth - strip.width, strip.contentX - delta));
                event.accepted = true;
            }
        }
        Repeater {
            model: root.directCount
            Cell {
                required property int index
                position: index
                entry: root.directItems[index] ?? null
            }
        }
    }
}
