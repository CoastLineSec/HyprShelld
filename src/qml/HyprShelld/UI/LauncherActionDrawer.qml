pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var actionModel
    property string desktopId: ""
    property string applicationName: ""
    property bool expanded: false
    property bool pending: false
    property bool activationPending: false
    property string errorText: ""
    property bool compact: false
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection
    property int currentActionIndex: 0

    readonly property color selectedForeground:
        ShellTheme.primaryContainerForeground

    signal activationRequested(string desktopId, string actionId)
    signal closeRequested()

    readonly property int actionCount: 1 + (
        pending || errorText.length > 0 ? 0 : actionRepeater.count
    )

    function actionAt(actionIndex) {
        if (actionIndex === 0)
            return primaryAction;
        return actionRepeater.itemAt(actionIndex - 1);
    }

    function focusCurrentAction(reason) {
        const selected = root.actionAt(root.currentActionIndex)
            as AbstractButton;
        if (selected)
            selected.forceActiveFocus(reason);
        else
            root.forceActiveFocus(reason);
    }

    function focusFirstAction() {
        root.currentActionIndex = 0;
        root.focusCurrentAction(Qt.PopupFocusReason);
    }

    function activateIndex(actionIndex) {
        if (root.activationPending || root.desktopId.length === 0)
            return;
        if (actionIndex === 0) {
            root.activationRequested(root.desktopId, "");
            return;
        }
        if (root.pending || root.errorText.length > 0)
            return;
        const actionButton = actionRepeater.itemAt(actionIndex - 1)
            as AbstractButton;
        const prefix = "launcherAction-";
        if (actionButton && actionButton.objectName.startsWith(prefix)) {
            const actionId = actionButton.objectName.slice(prefix.length);
            if (actionId.length > 0)
                root.activationRequested(root.desktopId, actionId);
        }
    }

    function moveSelection(delta) {
        root.currentActionIndex = Math.max(
            0,
            Math.min(root.actionCount - 1, root.currentActionIndex + delta)
        );
        actionFlickable.ensureCurrentVisible();
        Qt.callLater(() => {
            root.focusCurrentAction(Qt.TabFocusReason);
        });
    }

    function clampCurrentAction() {
        root.currentActionIndex = Math.max(
            0,
            Math.min(
                root.currentActionIndex,
                Math.max(0, root.actionCount - 1)
            )
        );
        if (root.expanded && root.activeFocus) {
            Qt.callLater(() => {
                root.focusCurrentAction(Qt.TabFocusReason);
            });
        }
    }

    objectName: "launcherActionDrawer"
    implicitHeight: expanded
        ? (compact
            ? (pending || errorText.length > 0 ? 160 : 154)
            : (pending || errorText.length > 0 ? 140 : 126))
        : 0
    visible: expanded
    opacity: expanded ? 1 : 0
    enabled: expanded
    clip: true
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Accessible.role: Accessible.Grouping
    Accessible.name: applicationName.length > 0
        ? qsTr("Actions for %1").arg(applicationName)
        : qsTr("Application actions")

    Behavior on implicitHeight {
        NumberAnimation {
            duration: root.animationsEnabled
                ? ShellTheme.transitionDuration : 0
            easing.type: Easing.OutCubic
        }
    }

    onExpandedChanged: {
        if (expanded)
            Qt.callLater(root.focusFirstAction);
    }

    onActionModelChanged: root.clampCurrentAction()
    onActionCountChanged: root.clampCurrentAction()
    onPendingChanged: root.clampCurrentAction()
    onErrorTextChanged: root.clampCurrentAction()

    Keys.onPressed: event => {
        const rtl = root.layoutDirection === Qt.RightToLeft;
        if (event.key === Qt.Key_Left) {
            root.moveSelection(rtl ? 1 : -1);
        } else if (event.key === Qt.Key_Right) {
            root.moveSelection(rtl ? -1 : 1);
        } else if (event.key === Qt.Key_Up) {
            root.moveSelection(-1);
        } else if (event.key === Qt.Key_Down) {
            root.moveSelection(1);
        } else if (event.key === Qt.Key_Home) {
            root.currentActionIndex = 0;
            actionFlickable.ensureCurrentVisible();
            Qt.callLater(() => {
                root.focusCurrentAction(Qt.TabFocusReason);
            });
        } else if (event.key === Qt.Key_End) {
            root.currentActionIndex = root.actionCount - 1;
            actionFlickable.ensureCurrentVisible();
            Qt.callLater(() => {
                root.focusCurrentAction(Qt.TabFocusReason);
            });
        } else if (event.key === Qt.Key_Return
                || event.key === Qt.Key_Enter
                || event.key === Qt.Key_Space) {
            root.activateIndex(root.currentActionIndex);
        } else if (event.key === Qt.Key_Escape) {
            root.closeRequested();
        } else {
            return;
        }
        event.accepted = true;
    }

    Rectangle {
        anchors.fill: parent
        radius: ControlMetrics.menuRadius
        color: ShellTheme.card
        border.width: 1
        border.color: ShellTheme.outline
    }

    Column {
        anchors.fill: parent
        anchors.margins: 10
        spacing: 7

        Item {
            width: parent.width
            height: 32

            Text {
                font.family: ShellTheme.fontFamily
                anchors.left: parent.left
                anchors.right: closeButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                text: root.applicationName.length > 0
                    ? qsTr("Actions for %1").arg(root.applicationName)
                    : qsTr("Application actions")
                color: ShellTheme.onSurface
                font.pixelSize: 13
                font.weight: Font.DemiBold
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
            }

            AbstractButton {
                font.family: ShellTheme.fontFamily
                id: closeButton

                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 44
                height: 44
                focusPolicy: Qt.NoFocus
                hoverEnabled: true

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close application actions")
                Accessible.onPressAction: root.closeRequested()

                onClicked: root.closeRequested()

                background: Rectangle {
                    radius: ControlMetrics.radius(height)
                    border.width: ControlMetrics.precise && closeButton.hovered ? 1 : 0
                    border.color: ShellTheme.primary
                    color: closeButton.down
                        ? ShellTheme.surfacePressed
                        : closeButton.hovered
                            ? ShellTheme.surfaceHover : "transparent"
                }

                contentItem: Text {
                    font.family: ShellTheme.fontFamily
                    text: "×"
                    color: ShellTheme.onSurface
                    font.pixelSize: 20
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                }
            }
        }

        Flickable {
            id: actionFlickable

            function ensureCurrentVisible() {
                const selected = root.currentActionIndex === 0
                    ? primaryAction
                    : actionRepeater.itemAt(root.currentActionIndex - 1);
                if (!selected)
                    return;
                const left = selected.x;
                const right = selected.x + selected.width;
                if (left < contentX)
                    contentX = left;
                else if (right > contentX + width)
                    contentX = right - width;
            }

            width: parent.width
            height: 50
            contentWidth: actionRow.implicitWidth
            contentHeight: height
            clip: true
            interactive: contentWidth > width
            boundsBehavior: Flickable.StopAtBounds
            flickableDirection: Flickable.HorizontalFlick

            Row {
                id: actionRow

                height: parent.height
                spacing: 8

                AbstractButton {
                    font.family: ShellTheme.fontFamily
                    id: primaryAction

                    objectName: "launcherAction-primary"
                    width: Math.max(112, primaryLabel.implicitWidth + 44)
                    height: 44
                    enabled: !root.activationPending
                    hoverEnabled: true
                    focusPolicy: Qt.StrongFocus

                    readonly property bool isCurrentAction:
                        root.currentActionIndex === 0

                    Accessible.role: Accessible.Button
                    Accessible.name: root.applicationName.length > 0
                        ? qsTr("Open %1").arg(root.applicationName)
                        : qsTr("Open application")
                    Accessible.checked: primaryAction.isCurrentAction
                    Accessible.onPressAction: root.activateIndex(0)

                    onActiveFocusChanged: {
                        if (activeFocus)
                            root.currentActionIndex = 0;
                    }
                    onClicked: root.activateIndex(0)

                    background: Rectangle {
                        radius: ControlMetrics.radius(height)
                        color: primaryAction.down
                            ? ShellTheme.surfacePressed
                            : primaryAction.isCurrentAction
                                ? ShellTheme.primaryContainer
                                : primaryAction.hovered
                                    ? ShellTheme.surfaceHover
                                    : ShellTheme.floating
                        border.width: primaryAction.isCurrentAction ? 2 : ControlMetrics.borderWidth
                        border.color: primaryAction.isCurrentAction
                            || (ControlMetrics.precise && primaryAction.hovered)
                            ? ShellTheme.primary : ShellTheme.outline
                    }

                    contentItem: Text {
                        font.family: ShellTheme.fontFamily
                        id: primaryLabel

                        text: root.activationPending
                            ? qsTr("Opening…") : qsTr("Open")
                        color: primaryAction.isCurrentAction
                            ? root.selectedForeground
                            : ShellTheme.onSurface
                        font.pixelSize: 13
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                    }
                }

                Repeater {
                    id: actionRepeater

                    model: root.actionModel

                    delegate: AbstractButton {
                        font.family: ShellTheme.fontFamily
                        id: actionButton

                        required property int index
                        required property string actionId
                        required property string name
                        required property url iconSource

                        objectName: "launcherAction-" + actionId
                        width: Math.max(112, actionLabel.implicitWidth + 34)
                        height: 44
                        visible: !root.pending
                            && root.errorText.length === 0
                        enabled: !root.pending && !root.activationPending
                        hoverEnabled: true
                        focusPolicy: Qt.StrongFocus

                        readonly property bool isCurrentAction:
                            root.currentActionIndex === index + 1

                        Accessible.role: Accessible.Button
                        Accessible.name: name
                        Accessible.checked: actionButton.isCurrentAction
                        Accessible.onPressAction:
                            root.activateIndex(index + 1)

                        onActiveFocusChanged: {
                            if (activeFocus)
                                root.currentActionIndex = index + 1;
                        }
                        onClicked: root.activateIndex(index + 1)

                        background: Rectangle {
                            radius: ControlMetrics.radius(height)
                            color: actionButton.down
                                ? ShellTheme.surfacePressed
                                : actionButton.isCurrentAction
                                    ? ShellTheme.primaryContainer
                                    : actionButton.hovered
                                        ? ShellTheme.surfaceHover
                                        : ShellTheme.floating
                            border.width: actionButton.isCurrentAction ? 2 : ControlMetrics.borderWidth
                            border.color: actionButton.isCurrentAction
                                || (ControlMetrics.precise && actionButton.hovered)
                                ? ShellTheme.primary : ShellTheme.outline
                        }

                        contentItem: Row {
                            spacing: 7

                            Image {
                                width: 18
                                height: 18
                                anchors.verticalCenter: parent.verticalCenter
                                source: actionButton.iconSource
                                sourceSize.width: 18
                                sourceSize.height: 18
                                fillMode: Image.PreserveAspectFit
                                asynchronous: true
                                visible: source.toString().length > 0
                                Accessible.ignored: true
                            }

                            Text {
                                font.family: ShellTheme.fontFamily
                                id: actionLabel

                                height: parent.height
                                text: actionButton.name
                                color: actionButton.isCurrentAction
                                    ? root.selectedForeground
                                    : ShellTheme.onSurface
                                font.pixelSize: 13
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                maximumLineCount: 1
                                textFormat: Text.PlainText
                            }
                        }
                    }
                }
            }
        }

        Row {
            width: parent.width
            height: root.compact ? 42 : 21
            spacing: 8
            visible: root.pending || root.errorText.length > 0

            LauncherBusyIndicator {
                objectName: "launcherActionProgress"
                width: 20
                height: 20
                running: root.pending && root.animationsEnabled
                visible: root.pending
                Accessible.role: Accessible.Indicator
                Accessible.name: qsTr("Loading application actions")
            }

            Text {
                font.family: ShellTheme.fontFamily
                width: Math.max(0, parent.width - 28)
                text: root.pending
                    ? qsTr("Loading additional actions…")
                    : root.errorText
                color: root.errorText.length > 0
                    ? ShellTheme.error : ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
                maximumLineCount: root.compact ? 2 : 1
                elide: Text.ElideRight
                textFormat: Text.PlainText
                Accessible.role: root.errorText.length > 0
                    ? Accessible.AlertMessage : Accessible.StaticText
            }
        }
    }
}
