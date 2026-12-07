pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    required property var widgetModel
    required property Component widgetDelegate
    required property var canShrink
    property bool verticalBar: false

    clip: true
    function scheduleLayout() { Qt.callLater(updateLayout); }
    onWidthChanged: scheduleLayout()
    onVerticalBarChanged: scheduleLayout()
    onWidgetModelChanged: scheduleLayout()

    // ScriptModel can move an existing delegate without changing its stacking
    // order. Position by model index and preserve space for adjacent controls.
    function updateLayout() {
        let total = 0;
        let flexible = 0;
        let count = 0;
        const spacing = 8;
        for (let i = 0; i < widgets.count; ++i) {
            const item = widgets.itemAt(i);
            if (!item || item.implicitWidth <= 0)
                continue;
            total += item.implicitWidth;
            ++count;
            if (verticalBar && canShrink(i))
                flexible += item.implicitWidth;
        }
        total += Math.max(0, count - 1) * spacing;
        implicitWidth = total;
        const ratio = flexible > 0 ? Math.max(0, 1 - Math.max(0, total - width) / flexible) : 1;
        let end = 0;
        for (let i = 0; i < widgets.count; ++i) {
            const item = widgets.itemAt(i);
            if (!item)
                continue;
            const length = item.implicitWidth * (verticalBar && canShrink(i) ? ratio : 1);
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
