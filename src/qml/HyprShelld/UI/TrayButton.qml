pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    required property var entry
    required property var client
    property var iconResolver
    property var tray: null
    property bool inPanel: false
    property string organizeToken: ""
    readonly property bool organizing: !!organizeToken
    readonly property bool draggable: !overflow && !!tray?.canEdit && tray.validId(entry?.id || "")
    readonly property bool dragging: !!token && tray?.drag?.token === token
    readonly property real displacement: tray?.offset(token) ?? 0
    readonly property bool inlineExpanded: overflow && !!tray?.expanded
    property string edge: "top"
    property bool selected: false
    property bool overflow: false
    property var overflowItems: []
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property string token: entry?.token || ""
    readonly property string hint: entry?.toolTip || text
    readonly property bool attention: overflow
        ? overflowItems.some(row => row.status === "NeedsAttention")
        : entry?.status === "NeedsAttention"

    readonly property bool showingOverflow: overflow && !organizing && !client?.menuToken
    readonly property int stripCell: (tray?.cell ?? 32) + 4
    readonly property int stripLength: Math.min(10, overflowItems.length) * stripCell + 20
    readonly property int panelWidth: showingOverflow ? (vertical ? 56 : stripLength) : 294
    readonly property int panelHeight: organizing ? 230 : showingOverflow ? (vertical ? stripLength : 56)
        : Math.min(420, Math.max(132, (tray?.organizer ? 96 : 58) + (client?.menuEntries || []).reduce(
            (height, row) => height + (row.separator ? 9 : 34), 0)))

    signal panelRequested()
    signal activated()
    signal expansionRequested()
    signal organizeRequested(string itemToken)

    function showActions(itemToken: string) {
        if (!tray?.canEdit || !itemToken)
            return;
        organizeToken = itemToken;
        if (selected)
            client.closeMenu();
        else
            panelRequested();
    }

    function organize() {
        if (!draggable)
            return;
        if (inPanel)
            organizeRequested(token);
        else
            showActions(token);
    }

    function invoke(context: bool) {
        if (!enabled || !client)
            return;
        organizeToken = "";
        if (overflow && tray?.inlineMode && (!context || inlineExpanded)) {
            expansionRequested();
            return;
        }
        if (overflow || ((context || entry?.menuOnly) && entry?.hasMenu)) {
            panelRequested();
            return;
        }
        const point = mapToGlobal(width / 2, height / 2);
        const x = Math.round(point.x);
        const y = Math.round(point.y);
        if (context || entry?.menuOnly ? client.contextMenu(token, x, y) : client.activate(token, x, y))
            activated();
    }

    objectName: overflow ? "trayOverflow" : "trayButton-" + token
    implicitWidth: FrameGeometry.trayCellSize
    implicitHeight: implicitWidth
    hoverEnabled: true
    text: inlineExpanded ? qsTr("Collapse tray icons") : overflow ? qsTr("More tray icons")
        : entry?.title || entry?.id || qsTr("Application")
    z: dragging ? 2 : 0
    transform: Translate {
        x: root.vertical ? 0 : root.displacement
        y: root.vertical ? root.displacement : 0
    }
    Accessible.name: text
    Accessible.description: attention ? qsTr("Needs attention. %1").arg(hint) : hint
    Accessible.ignored: !enabled
    // A registration can disappear while the pointer is held over a slot.
    property string pressedToken: ""
    onPressed: pressedToken = token
    onClicked: { if (pressedToken === token) invoke(false); }
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    Keys.onMenuPressed: event => {
        if (event.modifiers & Qt.ShiftModifier)
            organize();
        else
            invoke(true);
    }
    Keys.onPressed: event => {
        if (!(event.modifiers & Qt.ControlModifier) || !draggable)
            return;
        if (event.key === (vertical ? Qt.Key_Up : Qt.Key_Left))
            event.accepted = tray.edit(token, "earlier");
        else if (event.key === (vertical ? Qt.Key_Down : Qt.Key_Right))
            event.accepted = tray.edit(token, "later");
    }
    DragHandler {
        id: dragHandler
        target: null
        enabled: root.draggable
        acceptedButtons: Qt.LeftButton
        xAxis.enabled: !root.vertical
        yAxis.enabled: root.vertical
        property string sourceToken: ""
        onGrabChanged: (transition, point) => {
            if (transition === PointerDevice.GrabExclusive) {
                sourceToken = root.token;
                root.tray.beginDrag(sourceToken, root.inPanel, root.vertical ? root.height : root.width);
            } else if (transition === PointerDevice.UngrabExclusive || transition === PointerDevice.CancelGrabExclusive) {
                root.tray?.finishDrag(sourceToken, transition === PointerDevice.UngrabExclusive);
                sourceToken = "";
            }
        }
        onActiveTranslationChanged: {
            if (sourceToken)
                root.tray?.shiftDrag(sourceToken, root.vertical ? activeTranslation.y : activeTranslation.x);
        }
    }
    Component.onDestruction: { if (dragHandler.sourceToken) tray?.finishDrag(dragHandler.sourceToken, false); }
    TapHandler {
        acceptedButtons: Qt.RightButton
        property string pressedToken: ""
        // A bar without keyboard focus may never receive Shift on Wayland.
        // A held right button also works for apps with native-only menus.
        property bool held: false
        longPressThreshold: 0.5
        onPressedChanged: {
            if (pressed) {
                pressedToken = root.token;
                held = false;
            }
        }
        onLongPressed: {
            if (pressedToken === root.token && root.draggable) {
                held = true;
                root.organize();
            }
        }
        onTapped: {
            if (held || pressedToken !== root.token)
                return;
            if (root.draggable && (point.modifiers & Qt.ShiftModifier))
                root.organize();
            else
                root.invoke(true);
        }
    }

    background: Rectangle {
        anchors.centerIn: parent
        width: Math.min(32, parent.width)
        height: Math.min(32, parent.height)
        radius: ControlMetrics.radius(height)
        color: root.dragging || root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.dragging || root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus || !root.selected ? ShellTheme.primary : ShellTheme.outline
    }

    contentItem: Item {
        Shape {
            anchors.centerIn: parent
            width: 16
            height: 16
            visible: root.overflow
            rotation: (root.inlineExpanded ? 180 : 0)
                + (root.edge === "top" ? 0 : root.edge === "bottom" ? 180 : root.edge === "left" ? -90 : 90)
            ShapePath {
                strokeColor: ShellTheme.onSurface
                strokeWidth: 1.9
                fillColor: "transparent"
                joinStyle: ShapePath.RoundJoin
                capStyle: ShapePath.RoundCap
                PathSvg { path: "M3,6 L8,11 L13,6" }
            }
        }
        TrayArtwork {
            anchors.centerIn: parent
            visible: !root.overflow
            entry: root.entry
            iconResolver: root.iconResolver
            preferences: root.tray?.preferences
            label: root.text
        }
        Rectangle {
            objectName: "trayAttention"
            anchors.centerIn: parent
            anchors.horizontalCenterOffset: 8
            anchors.verticalCenterOffset: -8
            visible: root.attention
            width: 8
            height: 8
            radius: 4
            color: ShellTheme.primary
            border.width: 1
            border.color: ShellTheme.card
        }
    }

    ToolTip {
        id: tip
        parent: root
        popupType: Popup.Window
        delay: 500
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down && !root.tray?.drag
        text: root.hint
        horizontalPadding: 12
        verticalPadding: 8
        width: Math.min(344, implicitWidth)
        background: Rectangle {
            color: ShellTheme.floating
            radius: ControlMetrics.radius(height)
            border.width: 1
            border.color: ShellTheme.outline
        }
        x: root.vertical ? (root.edge === "left" ? root.width + 4 : -implicitWidth - 4) : (root.width - implicitWidth) / 2
        y: root.vertical ? (root.height - implicitHeight) / 2 : (root.edge === "top" ? root.height + 4 : -implicitHeight - 4)
        contentItem: Text {
            text: tip.text
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
            font.family: ShellTheme.fontFamily
            font.pixelSize: 13
            maximumLineCount: 5
            wrapMode: Text.Wrap
            elide: Text.ElideRight
        }
    }
}
