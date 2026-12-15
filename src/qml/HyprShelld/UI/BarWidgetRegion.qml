pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    required property var widgetModel
    required property Component widgetDelegate
    required property var canShrink
    property var isTray: index => false
    property bool verticalBar: false
    // The Settings preview scales the rail to fit fixed items, while a
    // workspace list can still collapse on a short side bar.
    property real preferredPreviewLength: 0

    // Settings and the live bar must give the same widgets room to contract.
    function canShrinkWidget(entry) {
        const factory = entry?.factory;
        if (factory === "keep-awake")
            return entry.settings?.display === "icon-remaining";
        if (factory === "night-light")
            return entry.settings?.display === "icon-temperature";
        if (factory === "keyboard-layout")
            return verticalBar || entry.settings?.display === "name" || entry.settings?.showCapsLock || entry.settings?.showNumLock;
        if (factory === "system-monitor")
            return ["graph", "graph-percent"].includes(entry.settings?.display);
        return verticalBar ? factory === "workspace-switcher" : ["time", "media", "active-window"].includes(factory);
    }

    // A zero-sized clip can leave old delegate pixels on the software renderer.
    visible: width > 0 && height > 0
    clip: true
    // A queued relayout can outlive the Settings delegate's QML context.
    property bool disposing: false
    Component.onDestruction: disposing = true
    function scheduleLayout() { Qt.callLater(updateLayout); }
    onWidthChanged: scheduleLayout()
    onVerticalBarChanged: scheduleLayout()
    onWidgetModelChanged: scheduleLayout()

    // ScriptModel can move an existing delegate without changing its stacking
    // order. Position by model index and preserve space for adjacent controls.
    function updateLayout() {
        if (disposing)
            return;
        let total = 0;
        let flexible = 0;
        let trayLength = 0;
        let trayCount = 0;
        let count = 0;
        const spacing = 8;
        for (let i = 0; i < widgets.count; ++i) {
            const item = widgets.itemAt(i);
            if (!item || item.implicitWidth <= 0)
                continue;
            total += item.implicitWidth;
            ++count;
            if (isTray(i)) {
                trayLength += item.implicitWidth;
                ++trayCount;
            } else if (canShrink(i))
                flexible += item.implicitWidth;
        }
        total += Math.max(0, count - 1) * spacing;
        preferredPreviewLength = verticalBar ? total - flexible + Math.min(flexible, 40) : total;
        implicitWidth = total;
        // Overflow icons before squeezing text. Keep a cell for the chevron
        // alongside fixed controls, even if the bar can only fit one icon.
        const fixed = total - trayLength - flexible;
        const trayBudget = Math.max(0, Math.min(width - fixed, Math.max(FrameGeometry.trayCellSize * trayCount, width - fixed - flexible)));
        const trayRatio = trayLength > 0 ? Math.min(1, trayBudget / trayLength) : 0;
        const ratio = flexible > 0 ? Math.max(0, Math.min(1, (width - fixed - trayLength * trayRatio) / flexible)) : 1;
        let end = 0;
        for (let i = 0; i < widgets.count; ++i) {
            const item = widgets.itemAt(i);
            if (!item)
                continue;
            const length = item.implicitWidth * (isTray(i) ? trayRatio : canShrink(i) ? ratio : 1);
            item.x = end > 0 && length > 0 ? end + spacing : end;
            item.width = length;
            end = item.x + length;
        }
    }

    Repeater {
        id: widgets
        model: root.widgetModel
        delegate: root.widgetDelegate
        onItemAdded: root.scheduleLayout()
        onItemRemoved: root.scheduleLayout()
    }
}
