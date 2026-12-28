pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

AbstractButton {
    font.family: ShellTheme.fontFamily
    id: root

    required property string resultId
    required property string resultKind
    required property string title
    required property string subtitle
    required property string excerptText
    required property url iconSource
    required property string primaryActionId
    required property string primaryActionLabel
    required property string secondaryActionId
    required property string secondaryActionLabel
    required property string badgeText

    property bool selected: false
    property bool busy: false
    property bool interactive: true
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection

    signal selectionRequested(string resultId, string resultKind)
    signal activationRequested(
        string resultId,
        string resultKind,
        string actionId
    )
    signal navigationRequested(int direction)

    function fallbackSymbol() {
        switch (root.resultKind) {
        case "application": return "▦";
        case "file": return "▤";
        case "folder": return "▰";
        case "settings": return "⚙";
        case "web": return "◎";
        default: return "•";
        }
    }

    objectName: "searchResult-" + resultKind + "-" + resultId
    implicitWidth: 520
    implicitHeight: excerptText.length > 0 && !busy ? 88 : 64
    // Control padding is physical; reserve the mirrored action's side too.
    leftPadding: mirrored ? (secondaryActionId.length > 0 ? 54 : 12) : 10
    rightPadding: mirrored ? 10 : (secondaryActionId.length > 0 ? 54 : 12)
    topPadding: 7
    bottomPadding: 7
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    enabled: interactive && !busy
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Accessible.role: Accessible.Button
    Accessible.name: title
    Accessible.description: {
        let description = subtitle;
        if (badgeText.length > 0) {
            description += (description.length > 0 ? ". " : "")
                + badgeText;
        }
        if (excerptText.length > 0) {
            description += (description.length > 0 ? ". " : "")
                + excerptText;
        }
        if (busy)
            description += (description.length > 0 ? ". " : "")
                + qsTr("Opening");
        return description;
    }
    Accessible.onPressAction: {
        if (root.enabled && root.primaryActionId.length > 0) {
            root.activationRequested(
                root.resultId,
                root.resultKind,
                root.primaryActionId
            );
        }
    }

    onClicked: {
        if (root.primaryActionId.length > 0) {
            root.activationRequested(
                root.resultId,
                root.resultKind,
                root.primaryActionId
            );
        }
    }

    onActiveFocusChanged: {
        if (activeFocus)
            root.selectionRequested(root.resultId, root.resultKind);
    }

    Keys.onPressed: event => {
        if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter) {
            if (root.enabled && root.primaryActionId.length > 0) {
                root.activationRequested(
                    root.resultId,
                    root.resultKind,
                    root.primaryActionId
                );
            }
        } else if (event.key === Qt.Key_Up) {
            root.navigationRequested(-1);
        } else if (event.key === Qt.Key_Down) {
            root.navigationRequested(1);
        } else if (event.key === Qt.Key_Home) {
            root.navigationRequested(-2);
        } else if (event.key === Qt.Key_End) {
            root.navigationRequested(2);
        } else if ((event.key === Qt.Key_Menu
                || (event.key === Qt.Key_F10
                    && (event.modifiers & Qt.ShiftModifier)))
                && root.secondaryActionId.length > 0) {
            root.activationRequested(
                root.resultId,
                root.resultKind,
                root.secondaryActionId
            );
        } else {
            return;
        }
        event.accepted = true;
    }

    background: Rectangle {
        radius: ControlMetrics.menuRadius
        color: root.down
            ? ShellTheme.surfacePressed
            : root.selected || root.activeFocus
                ? ShellTheme.primaryContainer
                : root.hovered
                    ? ShellTheme.surfaceHover : ShellTheme.card
        border.width: root.selected || root.activeFocus ? 2 : 1
        border.color: root.selected || root.activeFocus || (ControlMetrics.precise && root.hovered)
            ? ShellTheme.primary : ShellTheme.outline

        Behavior on color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
                easing.type: Easing.OutCubic
            }
        }

        Behavior on border.color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
            }
        }
    }

    contentItem: Row {
        spacing: 11

        Rectangle {
            id: iconWell
            readonly property string prefix: "qrc:/hyprshelld/icons/light/"
            readonly property string artwork: root.iconSource.toString().startsWith(prefix)
                ? ShellTheme.appIcon(root.iconSource.toString().slice(prefix.length, -10)) : ""
            width: 44
            height: 44
            anchors.verticalCenter: parent.verticalCenter
            radius: ControlMetrics.menuRadius
            color: artwork ? "transparent" : root.selected || root.activeFocus
                ? ShellTheme.floating : ShellTheme.well
            border.width: artwork ? 0 : 1
            border.color: ShellTheme.outline

            Image {
                id: resultIcon

                anchors.fill: parent
                anchors.margins: iconWell.artwork ? 0 : 7
                source: iconWell.artwork || root.iconSource
                sourceSize: Qt.size(88, 88)
                mipmap: true
                asynchronous: true
                fillMode: Image.PreserveAspectFit
                visible: status === Image.Ready
                Accessible.ignored: true
            }

            Text {
                font.family: ShellTheme.fontFamily
                anchors.centerIn: parent
                visible: resultIcon.status !== Image.Ready
                text: root.fallbackSymbol()
                color: root.selected || root.activeFocus
                    ? ShellTheme.primaryContainerForeground
                    : ShellTheme.onSurfaceMuted
                font.pixelSize: 18
                textFormat: Text.PlainText
                Accessible.ignored: true
            }
        }

        Column {
            width: Math.max(
                0,
                parent.width - 44
                    - (badge.visible ? badge.implicitWidth : 0)
                    - parent.spacing * (badge.visible ? 2 : 1)
            )
            anchors.verticalCenter: parent.verticalCenter
            spacing: 3

            Text {
                font.family: ShellTheme.fontFamily
                width: parent.width
                text: root.title
                color: root.selected || root.activeFocus
                    ? ShellTheme.primaryContainerForeground
                    : ShellTheme.onSurface
                font.pixelSize: 14
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
            }

            Text {
                font.family: ShellTheme.fontFamily
                width: parent.width
                visible: root.subtitle.length > 0 || root.busy
                text: root.busy ? qsTr("Opening…") : root.subtitle
                color: root.selected || root.activeFocus
                    ? ShellTheme.primaryContainerForeground
                    : ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                elide: Text.ElideMiddle
                maximumLineCount: 1
                textFormat: Text.PlainText
            }

            Text {
                font.family: ShellTheme.fontFamily
                objectName: root.objectName + "-excerpt"
                width: parent.width
                visible: root.excerptText.length > 0 && !root.busy
                text: root.excerptText
                color: root.selected || root.activeFocus
                    ? ShellTheme.primaryContainerForeground
                    : ShellTheme.onSurfaceMuted
                opacity: 0.9
                font.pixelSize: 11
                wrapMode: Text.Wrap
                elide: Text.ElideRight
                maximumLineCount: 2
                textFormat: Text.PlainText
            }
        }

        Rectangle {
            id: badge

            anchors.verticalCenter: parent.verticalCenter
            visible: root.badgeText.length > 0
            implicitWidth: badgeLabel.implicitWidth + 14
            implicitHeight: 24
            radius: 8
            color: root.selected || root.activeFocus
                ? ShellTheme.floating : ShellTheme.well
            border.width: 1
            border.color: ShellTheme.outline

            Text {
                font.family: ShellTheme.fontFamily
                id: badgeLabel

                anchors.centerIn: parent
                text: root.badgeText
                color: root.selected || root.activeFocus
                    ? ShellTheme.primaryContainerForeground
                    : ShellTheme.onSurfaceMuted
                font.pixelSize: 10
                font.weight: Font.DemiBold
                textFormat: Text.PlainText
            }
        }
    }

    AbstractButton {
        font.family: ShellTheme.fontFamily
        id: secondaryButton

        objectName: root.objectName + "-secondary"
        anchors.right: parent.right
        anchors.rightMargin: 4
        anchors.verticalCenter: parent.verticalCenter
        width: 44
        height: 44
        visible: root.secondaryActionId.length > 0
        enabled: visible && !root.busy
        focusPolicy: Qt.TabFocus
        hoverEnabled: true

        Accessible.role: Accessible.Button
        Accessible.name: root.secondaryActionLabel.length > 0
            ? root.secondaryActionLabel
            : qsTr("More actions for %1").arg(root.title)
        Accessible.onPressAction: secondaryButton.clicked()

        onClicked: root.activationRequested(
            root.resultId,
            root.resultKind,
            root.secondaryActionId
        )

        background: Rectangle {
            radius: ControlMetrics.radius(height)
            color: secondaryButton.down
                ? ShellTheme.surfacePressed
                : secondaryButton.hovered || secondaryButton.activeFocus
                    ? ShellTheme.surfaceHover : "transparent"
            border.width: secondaryButton.activeFocus ? 2
                : ControlMetrics.precise && secondaryButton.hovered ? 1 : 0
            border.color: ShellTheme.primary
        }

        contentItem: Text {
            font.family: ShellTheme.fontFamily
            text: "⋯"
            color: root.selected || root.activeFocus
                ? ShellTheme.primaryContainerForeground
                : ShellTheme.onSurface
            font.pixelSize: 18
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
        }
    }

    HoverHandler {
        blocking: false

        onHoveredChanged: {
            if (hovered && !root.selected)
                root.selectionRequested(root.resultId, root.resultKind);
        }
    }
}
