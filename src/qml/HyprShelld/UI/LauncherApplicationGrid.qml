pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var applicationModel
    property string selectedDesktopId: ""
    property int selectedApplicationIndex: -1
    property string activationPendingDesktopId: ""
    property bool interactive: true
    property bool animationsEnabled: true
    property bool keyboardNavigationActive: false
    property int layoutDirection: Application.layoutDirection

    signal selectionRequested(string desktopId)
    signal activateRequested(string desktopId)
    signal actionsRequested(string desktopId, string applicationName)

    readonly property int columnCount: Math.max(
        2,
        Math.min(6, Math.floor(Math.max(width, 208) / 116))
    )
    readonly property int visibleRowCount: Math.max(
        1,
        Math.floor(Math.max(height, applicationView.cellHeight)
            / applicationView.cellHeight)
    )
    readonly property int count: applicationView.count

    function boundedIndex(candidate) {
        if (applicationView.count === 0)
            return -1;
        return Math.max(0, Math.min(applicationView.count - 1, candidate));
    }

    function publishCurrentSelection() {
        const item = applicationView.currentItem as LauncherApplicationTile;
        if (root.interactive && item && item.desktopId.length > 0)
            root.selectionRequested(item.desktopId);
    }

    function focusCurrentTile(reason) {
        const item = applicationView.currentItem as LauncherApplicationTile;
        if (item)
            item.forceActiveFocus(reason);
        else
            applicationView.forceActiveFocus(reason);
    }

    function selectIndex(candidate) {
        if (!root.interactive)
            return;
        const nextIndex = root.boundedIndex(candidate);
        if (nextIndex < 0)
            return;
        applicationView.followWheel = false;
        applicationView.currentIndex = nextIndex;
        applicationView.positionViewAtIndex(nextIndex, GridView.Contain);
        Qt.callLater(root.publishCurrentSelection);
        if (root.keyboardNavigationActive && applicationView.activeFocus) {
            Qt.callLater(() => {
                root.focusCurrentTile(Qt.TabFocusReason);
            });
        }
    }

    function focusSelection() {
        root.keyboardNavigationActive = true;
        if (applicationView.count > 0) {
            const nextIndex = root.selectedApplicationIndex >= 0
                ? root.selectedApplicationIndex : 0;
            applicationView.currentIndex = root.boundedIndex(nextIndex);
            applicationView.positionViewAtIndex(
                applicationView.currentIndex,
                GridView.Contain
            );
        }
        applicationView.forceActiveFocus(Qt.TabFocusReason);
        Qt.callLater(() => {
            root.focusCurrentTile(Qt.TabFocusReason);
        });
    }

    function moveHorizontal(direction) {
        if (applicationView.count === 0)
            return;
        const current = Math.max(0, applicationView.currentIndex);
        const currentRow = Math.floor(current / root.columnCount);
        const candidate = current + direction;
        if (candidate < 0 || candidate >= applicationView.count
                || Math.floor(candidate / root.columnCount) !== currentRow) {
            return;
        }
        root.selectIndex(candidate);
    }

    function moveVertical(direction) {
        if (applicationView.count === 0)
            return;
        root.selectIndex(
            Math.max(0, applicationView.currentIndex)
                + direction * root.columnCount
        );
    }

    function activateCurrent() {
        const item = applicationView.currentItem as LauncherApplicationTile;
        if (!root.interactive || !item || item.desktopId.length === 0
                || item.busy) {
            return;
        }
        root.selectionRequested(item.desktopId);
        root.activateRequested(item.desktopId);
    }

    function requestCurrentActions() {
        const item = applicationView.currentItem as LauncherApplicationTile;
        if (!root.interactive || !item || !item.hasActions
                || item.desktopId.length === 0) {
            return;
        }
        root.selectionRequested(item.desktopId);
        root.actionsRequested(item.desktopId, item.name);
    }

    objectName: "launcherApplicationGrid"
    implicitWidth: 520
    implicitHeight: 420
    enabled: interactive
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Applications")
    Accessible.description: qsTr(
        "Use the arrow keys to move, Enter to open, and the Menu key for more actions."
    )

    // A reload can interrupt the turn between an arrow press and its
    // deferred selection request, even if the same rows come back.
    onInteractiveChanged: {
        applicationView.followWheel = false;
        applicationView.cancelFlick();
        alignSelection();
        if (interactive && selectedApplicationIndex >= 0)
            applicationView.positionViewAtIndex(selectedApplicationIndex, GridView.Contain);
    }
    onSelectedApplicationIndexChanged: alignSelection()

    function selectUnderPointer(position: point) {
        if (!root.interactive || !root.visible)
            return;
        if (applicationView.followWheel)
            applicationView.wheelPosition = position;
        const local = applicationView.mapFromItem(null, position);
        if (!applicationView.contains(local))
            return;
        const at = applicationView.contentItem.mapFromItem(null, position);
        const tile = applicationView.itemAt(at.x, at.y) as LauncherApplicationTile;
        if (!tile || tile.busy)
            return;
        if (root.activeFocus && !applicationView.activeFocus)
            applicationView.forceActiveFocus(Qt.MouseFocusReason);
        root.keyboardNavigationActive = false;
        const index = applicationView.indexAt(at.x, at.y);
        if (index >= 0 && tile.desktopId !== root.selectedDesktopId) {
            applicationView.currentIndex = index;
            root.selectionRequested(tile.desktopId);
        }
    }

    function alignSelection() {
        if (selectedApplicationIndex >= 0
                && selectedApplicationIndex < applicationView.count
                && applicationView.currentIndex !== selectedApplicationIndex) {
            applicationView.currentIndex = selectedApplicationIndex;
            applicationView.positionViewAtIndex(
                selectedApplicationIndex,
                GridView.Contain
            );
            if (applicationView.activeFocus) {
                Qt.callLater(() => {
                    root.focusCurrentTile(Qt.TabFocusReason);
                });
            }
        }
    }

    onApplicationModelChanged: Qt.callLater(() => {
        if (applicationView.count === 0) {
            applicationView.currentIndex = -1;
        } else if (root.selectedApplicationIndex >= 0) {
            applicationView.currentIndex = root.boundedIndex(
                root.selectedApplicationIndex
            );
        } else if (applicationView.currentIndex < 0) {
            applicationView.currentIndex = 0;
        }
    })

    GridView {
        id: applicationView

        anchors.fill: parent
        anchors.rightMargin: 2
        model: root.applicationModel
        property bool followWheel: false
        property point wheelPosition

        WheelHandler {
            target: null
            blocking: false
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: {
                applicationView.wheelPosition = point.scenePosition;
                applicationView.followWheel = root.interactive
                    && applicationView.contentHeight > applicationView.height;
            }
        }

        onMovementEnded: followWheel = false
        onContentYChanged: {
            if (followWheel)
                root.selectUnderPointer(wheelPosition);
        }

        clip: true
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        // Keyboard navigation scrolls explicitly. Following the hovered
        // index here would pull a partially visible tile back during a flick.
        highlightFollowsCurrentItem: false
        activeFocusOnTab: root.interactive
        currentIndex: root.selectedApplicationIndex >= 0
            ? root.selectedApplicationIndex : count > 0 ? 0 : -1
        cellWidth: width / root.columnCount
        cellHeight: 132
        highlightMoveDuration: root.animationsEnabled ? 110 : 0
        reuseItems: true

        onActiveFocusChanged: {
            if (activeFocus) {
                root.keyboardNavigationActive = true;
                Qt.callLater(() => {
                    if (root.keyboardNavigationActive)
                        root.focusCurrentTile(Qt.TabFocusReason);
                });
            }
        }

        Keys.onPressed: event => {
            const rtl = root.layoutDirection === Qt.RightToLeft;
            if (event.key === Qt.Key_Left) {
                root.keyboardNavigationActive = true;
                root.moveHorizontal(rtl ? 1 : -1);
            } else if (event.key === Qt.Key_Right) {
                root.keyboardNavigationActive = true;
                root.moveHorizontal(rtl ? -1 : 1);
            } else if (event.key === Qt.Key_Up) {
                root.keyboardNavigationActive = true;
                root.moveVertical(-1);
            } else if (event.key === Qt.Key_Down) {
                root.keyboardNavigationActive = true;
                root.moveVertical(1);
            } else if (event.key === Qt.Key_Home) {
                root.keyboardNavigationActive = true;
                root.selectIndex(0);
            } else if (event.key === Qt.Key_End) {
                root.keyboardNavigationActive = true;
                root.selectIndex(applicationView.count - 1);
            } else if (event.key === Qt.Key_PageUp) {
                root.keyboardNavigationActive = true;
                root.selectIndex(applicationView.currentIndex
                    - root.columnCount * root.visibleRowCount);
            } else if (event.key === Qt.Key_PageDown) {
                root.keyboardNavigationActive = true;
                root.selectIndex(applicationView.currentIndex
                    + root.columnCount * root.visibleRowCount);
            } else if (event.key === Qt.Key_Return
                    || event.key === Qt.Key_Enter
                    || event.key === Qt.Key_Space) {
                root.activateCurrent();
            } else if (event.key === Qt.Key_Menu
                    || (event.key === Qt.Key_F10
                        && (event.modifiers & Qt.ShiftModifier))) {
                root.requestCurrentActions();
            } else {
                return;
            }
            event.accepted = true;
        }

        ScrollBar.vertical: ScrollBar {
            policy: applicationView.contentHeight > applicationView.height
                ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        delegate: LauncherApplicationTile {
            id: applicationTile

            required property int index

            width: Math.max(96, applicationView.cellWidth - 8)
            height: 124
            x: 4
            selected: root.selectedDesktopId.length > 0
                ? desktopId === root.selectedDesktopId
                : index === root.selectedApplicationIndex
            busy: desktopId === root.activationPendingDesktopId
            animationsEnabled: root.animationsEnabled
            layoutDirection: root.layoutDirection

            onPrimaryRequested: {
                if (!root.interactive)
                    return;
                applicationView.currentIndex = index;
                root.selectionRequested(desktopId);
                root.activateRequested(desktopId);
            }
            onActionsRequested: {
                if (!root.interactive)
                    return;
                applicationView.currentIndex = index;
                root.selectionRequested(desktopId);
                root.actionsRequested(desktopId, name);
            }
        }
    }
}
