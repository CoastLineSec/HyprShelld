pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property string appName
    required property var target
    required property var destinations
    signal actionRequested(string action, var destination)
    signal dismissRequested()

    objectName: "activeWindowPanel"
    implicitWidth: 264
    implicitHeight: 274
    focus: true
    clip: true

    property bool choosing: false
    readonly property bool restore: (target?.fullscreenMode ?? 0) > 0
    readonly property bool tile: target?.floating === true
    readonly property string maximizeHint: target && !target.canMaximize
        ? qsTr("Hyprland cannot maximize or restore a specific window in this mode.") : ""
    readonly property var actions: [
        { id: restore ? "restore" : "maximize", label: restore ? qsTr("Restore") : qsTr("Maximize"),
          available: target?.canMaximize === true },
        { id: tile ? "tile" : "float", label: tile ? qsTr("Tile") : qsTr("Float"),
          available: target?.canFloat === true },
        { id: "move", label: qsTr("Move to workspace…"), available: !!target && !!destinations?.length },
        { id: "close", label: qsTr("Close window"), available: target?.canClose === true }
    ]

    function choose(row: var) {
        if (!enabled || !target || !row)
            return;
        if (choosing) {
            const destination = destinations.find(item => item.id === row.id && item.label === row.label);
            if (destination)
                actionRequested("move", destination);
        } else if (actions.some(item => item.id === row.id && item.available)) {
            if (row.id === "move")
                choosing = true;
            else
                actionRequested(row.id, null);
        }
    }

    function goBack() {
        if (!choosing) {
            dismissRequested();
            return;
        }
        choosing = false;
        menu.currentIndex = actions.findIndex(row => row.id === "move" && row.available);
        menu.forceActiveFocus(Qt.BacktabFocusReason);
    }

    function step(delta: int) {
        const rows = menu.model;
        for (let i = 1; i <= rows.length; ++i) {
            const index = (menu.currentIndex + i * delta + rows.length) % rows.length;
            if (choosing || rows[index].available) {
                menu.currentIndex = index;
                menu.positionViewAtIndex(index, ListView.Contain);
                return;
            }
        }
    }

    Keys.onEscapePressed: dismissRequested()
    Keys.onBackPressed: goBack()
    Keys.onLeftPressed: goBack()
    onEnabledChanged: if (enabled) choosing = false
    onDestinationsChanged: if (!destinations?.length) choosing = false

    Item {
        anchors.fill: parent
        anchors.margins: 10

        ShellButton {
            id: back
            objectName: "activeWindowBack"
            visible: root.choosing
            width: 36
            height: 36
            flat: true
            text: "‹"
            horizontalPadding: 0
            font.pixelSize: 22
            Accessible.name: qsTr("Back")
            onClicked: root.goBack()
        }
        Text {
            objectName: "activeWindowHeading"
            anchors.left: parent.left
            anchors.leftMargin: back.visible ? back.width + 4 : 12
            anchors.right: dismiss.left
            anchors.rightMargin: 6
            height: 36
            verticalAlignment: Text.AlignVCenter
            text: root.choosing ? qsTr("Move to workspace") : root.appName
            textFormat: Text.PlainText
            maximumLineCount: 1
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: 15
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        ShellButton {
            id: dismiss
            objectName: "activeWindowDismiss"
            anchors.right: parent.right
            width: 36
            height: 36
            flat: true
            text: "×"
            horizontalPadding: 0
            font.pixelSize: 18
            Accessible.name: qsTr("Close menu")
            onClicked: root.dismissRequested()
        }
        Rectangle {
            y: 39
            x: 10
            width: Math.max(0, parent.width - 20)
            height: 1
            color: ShellTheme.outline
        }
        ListView {
            id: menu

            objectName: "activeWindowMenu"
            anchors.fill: parent
            anchors.topMargin: 44
            focus: true
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ScrollBar {}
            HoverHandler {
                id: pointer
                // Only actual pointer movement changes the keyboard selection.
                // Scrolling the rows under a stationary pointer must leave it alone.
                readonly property point location: menu.mapFromItem(null, point.scenePosition.x, point.scenePosition.y)
                onLocationChanged: {
                    if (!hovered)
                        return;
                    const row = menu.indexAt(location.x, menu.contentY + location.y);
                    if (row >= 0 && (root.choosing || menu.model[row]?.available))
                        menu.currentIndex = row;
                }
            }
            ToolTip.visible: enabled && !root.choosing && root.maximizeHint.length > 0 && pointer.hovered
                && indexAt(pointer.location.x, contentY + pointer.location.y) === 0
            ToolTip.delay: 500
            ToolTip.text: root.maximizeHint
            spacing: root.choosing ? 0 : 4
            model: root.choosing ? root.destinations : root.actions
            keyNavigationEnabled: false
            onModelChanged: {
                currentIndex = root.choosing ? 0 : root.actions.findIndex(row => row.available);
                positionViewAtBeginning();
            }
            Keys.onUpPressed: root.step(-1)
            Keys.onDownPressed: root.step(1)
            Keys.onRightPressed: {
                if (!root.choosing && model[currentIndex]?.id === "move")
                    root.choose(model[currentIndex]);
            }
            Keys.onReturnPressed: root.choose(model[currentIndex])
            Keys.onEnterPressed: root.choose(model[currentIndex])
            Keys.onSpacePressed: root.choose(model[currentIndex])

            delegate: ShellItemDelegate {
                id: action

                required property var modelData
                required property int index
                objectName: (root.choosing ? "activeWindowWorkspace-" : "activeWindowAction-") + modelData.id
                width: menu.width
                height: root.choosing ? 44 : 48
                enabled: !!root.target && (root.choosing || modelData.available === true)
                hoverEnabled: false
                focusPolicy: Qt.NoFocus
                highlighted: enabled && menu.activeFocus && menu.currentIndex === index
                text: modelData.label
                Accessible.name: text
                Accessible.description: !root.choosing && index === 0 ? root.maximizeHint : ""
                onClicked: root.choose(modelData)
                contentItem: Text {
                    leftPadding: 6
                    rightPadding: 10
                    text: action.text
                    textFormat: Text.PlainText
                    maximumLineCount: 1
                    elide: Text.ElideRight
                    verticalAlignment: Text.AlignVCenter
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 14
                    color: !action.enabled ? ShellTheme.onSurfaceDisabled
                        : !root.choosing && action.modelData.id === "close" ? ShellTheme.error : ShellTheme.onSurface
                }
            }
        }
    }
}
