pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    font.family: ShellTheme.fontFamily
    id: root

    required property string desktopId
    required property string name
    required property string genericName
    required property string comment
    required property url iconSource
    required property bool hasActions
    property bool selected: false
    property bool busy: false
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection

    readonly property color selectedForeground:
        ShellTheme.primaryContainerForeground

    signal primaryRequested()
    signal actionsRequested()
    signal selectionRequested()
    signal pointerMoved()

    function fallbackInitial() {
        const candidate = root.name.trim();
        return candidate.length > 0 ? candidate.charAt(0).toUpperCase() : "?";
    }

    objectName: "launcherApplication-" + desktopId
    implicitWidth: 132
    implicitHeight: 126
    hoverEnabled: true
    focusPolicy: Qt.ClickFocus
    enabled: !busy
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.description: {
        const details = root.comment.length > 0
            ? root.comment : root.genericName;
        if (root.busy)
            return qsTr("%1. Opening.").arg(details);
        if (root.hasActions)
            return qsTr("%1. More actions are available.").arg(details);
        return details;
    }
    Accessible.onPressAction: root.primaryRequested()

    onClicked: root.primaryRequested()
    Keys.onPressed: event => {
        if (event.key === Qt.Key_Menu
                || (event.key === Qt.Key_F10
                    && (event.modifiers & Qt.ShiftModifier))) {
            if (root.hasActions) {
                root.actionsRequested();
                event.accepted = true;
            }
        }
    }

    background: Rectangle {
        radius: ControlMetrics.menuRadius
        color: root.down
            ? ShellTheme.surfacePressed
            : root.selected
                ? ShellTheme.primaryContainer
                : root.hovered
                    ? ShellTheme.surfaceHover : ShellTheme.card
        border.width: root.activeFocus || root.selected ? 2 : 1
        border.color: root.activeFocus || root.selected || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline

        Behavior on color {
            enabled: root.animationsEnabled && !!root.Window.window?.visible
            ColorAnimation { duration: ShellTheme.transitionDuration }
        }

        Behavior on border.color {
            enabled: root.animationsEnabled && !!root.Window.window?.visible
            ColorAnimation { duration: ShellTheme.transitionDuration }
        }
    }

    contentItem: Item {
        implicitWidth: 116
        implicitHeight: 110

        Rectangle {
            id: iconWell

            width: 52
            height: 52
            radius: ControlMetrics.menuRadius
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.top: parent.top
            anchors.topMargin: 8
            readonly property string artwork: ShellTheme.desktopIcon(root.desktopId)
            color: artwork ? "transparent" : root.selected ? ShellTheme.floating : ShellTheme.well
            border.width: artwork ? 0 : 1
            border.color: ShellTheme.outline

            Image {
                id: applicationIcon

                anchors.fill: parent
                anchors.margins: iconWell.artwork ? 0 : 7
                source: iconWell.artwork || root.iconSource
                sourceSize: Qt.size(104, 104)
                mipmap: true
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                visible: status === Image.Ready
                Accessible.ignored: true
            }

            Text {
                font.family: ShellTheme.fontFamily
                anchors.centerIn: parent
                visible: applicationIcon.status !== Image.Ready
                text: root.fallbackInitial()
                color: root.selected
                    ? root.selectedForeground
                    : ShellTheme.onSurface
                font.pixelSize: 22
                font.weight: Font.DemiBold
                textFormat: Text.PlainText
                Accessible.ignored: true
            }
        }

        Text {
            font.family: ShellTheme.fontFamily
            id: nameLabel

            anchors.top: iconWell.bottom
            anchors.topMargin: 8
            anchors.left: parent.left
            anchors.right: parent.right
            horizontalAlignment: Text.AlignHCenter
            text: root.name
            color: root.selected
                ? root.selectedForeground : ShellTheme.onSurface
            font.pixelSize: 14
            font.weight: Font.DemiBold
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        Text {
            font.family: ShellTheme.fontFamily
            anchors.top: nameLabel.bottom
            anchors.topMargin: 2
            anchors.left: parent.left
            anchors.right: parent.right
            horizontalAlignment: Text.AlignHCenter
            text: root.busy
                ? qsTr("Opening…")
                : root.genericName.length > 0
                    ? root.genericName : root.comment
            color: root.selected
                ? root.selectedForeground
                : ShellTheme.onSurfaceMuted
            font.pixelSize: 11
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }
    }

    Rectangle {
        anchors.top: parent.top
        anchors.topMargin: 9
        anchors.left: parent.left
        anchors.leftMargin: 9
        width: 8
        height: 8
        radius: 4
        color: ShellTheme.primary
        visible: root.busy

        SequentialAnimation on opacity {
            running: root.busy && root.animationsEnabled
                && root.visible && !!root.Window.window?.visible
            loops: Animation.Infinite
            NumberAnimation { to: 0.25; duration: 420 }
            NumberAnimation { to: 1.0; duration: 420 }
        }
    }

    AbstractButton {
        font.family: ShellTheme.fontFamily
        id: moreButton

        anchors.top: parent.top
        anchors.topMargin: 4
        anchors.right: parent.right
        anchors.rightMargin: 4
        width: 44
        height: 44
        visible: root.hasActions
        enabled: visible && !root.busy
        focusPolicy: Qt.ClickFocus
        hoverEnabled: true

        Accessible.role: Accessible.Button
        Accessible.name: qsTr("More actions for %1").arg(root.name)
        Accessible.onPressAction: root.actionsRequested()

        onClicked: root.actionsRequested()

        background: Rectangle {
            radius: ControlMetrics.radius(height)
            color: moreButton.down
                ? ShellTheme.surfacePressed
                : moreButton.hovered || moreButton.activeFocus
                    ? ShellTheme.surfaceHover : "transparent"
            border.width: moreButton.activeFocus ? 2
                : ControlMetrics.precise && moreButton.hovered ? 1 : 0
            border.color: ShellTheme.primary
        }

        contentItem: Text {
            font.family: ShellTheme.fontFamily
            text: "⋮"
            color: root.selected
                ? root.selectedForeground : ShellTheme.onSurface
            font.pixelSize: 20
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
        }
    }

    TapHandler {
        acceptedButtons: Qt.RightButton
        enabled: root.hasActions && !root.busy
        onTapped: root.actionsRequested()
    }

    HoverHandler {
        property point lastScenePosition
        property bool positionKnown: false
        blocking: false

        onHoveredChanged: {
            if (hovered) {
                lastScenePosition = point.scenePosition;
                positionKnown = true;
                root.pointerMoved();
                if (!root.selected)
                    root.selectionRequested();
            } else {
                positionKnown = false;
            }
        }
        onPointChanged: {
            if (!hovered)
                return;
            // Point updates also occur with a stationary cursor. Those must
            // not replace a selection the user just moved with the keyboard.
            const position = point.scenePosition;
            const moved = !positionKnown
                || position.x !== lastScenePosition.x
                || position.y !== lastScenePosition.y;
            lastScenePosition = position;
            positionKnown = true;
            if (moved && !root.selected) {
                root.pointerMoved();
                root.selectionRequested();
            }
        }
    }
}
