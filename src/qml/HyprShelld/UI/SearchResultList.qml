pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var resultModel
    required property string sourceId
    required property string sourceTitle

    property string selectedResultId: ""
    property int selectedResultIndex: -1
    property string activationPendingResultId: ""
    property string status: "ready"
    property bool queryPending: false
    property string errorText: ""
    property string emptyTitle: qsTr("No results")
    property string emptyDescription: qsTr("Try a different search.")
    property bool interactive: true
    property bool retainedResultsAvailable: false
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection
    property int maxRows: -1

    readonly property bool usable: status === "ready"
        || status === "degraded"
        || status === "partial"
        || status === "changes-delayed"
        || (retainedResultsAvailable
            && (status === "updating" || status === "failed"))
    readonly property bool busyStatus: status === "initializing"
        || status === "loading"
        || status === "building"
        || status === "updating"
        || status === "deleting"
    readonly property int effectiveCount: maxRows < 0
        ? resultView.count : Math.min(maxRows, resultView.count)
    readonly property string statusMessage: {
        if (root.errorText.length > 0)
            return root.errorText;
        if (root.retainedResultsAvailable && root.status === "updating")
            return qsTr("Updating the index; saved results remain available.");
        if (root.retainedResultsAvailable && root.status === "failed")
            return qsTr("The update failed. Saved results remain available.");
        return "";
    }
    readonly property bool warningStatus: root.status === "degraded"
        || root.status === "partial" || root.status === "changes-delayed"
        || (root.retainedResultsAvailable
            && (root.status === "updating" || root.status === "failed"))

    signal selectionRequested(string resultId, string resultKind)
    signal activationRequested(
        string resultId,
        string resultKind,
        string actionId
    )
    signal retryRequested()
    signal navigationBoundaryRequested(int direction)

    function statusTitle() {
        switch (root.status) {
        case "initializing":
        case "loading": return qsTr("Loading %1…").arg(root.sourceTitle);
        case "building": return qsTr("Building the local index…");
        case "updating": return qsTr("Updating %1…").arg(root.sourceTitle);
        case "deleting": return qsTr("Deleting the stored index…");
        case "off": return qsTr("%1 search is off").arg(root.sourceTitle);
        case "needs-folders": return qsTr("Choose folders in Settings");
        case "failed": return qsTr("%1 search failed").arg(root.sourceTitle);
        default: return qsTr("%1 is unavailable").arg(root.sourceTitle);
        }
    }

    function statusDescription() {
        if (root.errorText.length > 0)
            return root.errorText;
        switch (root.status) {
        case "building":
        case "updating":
            return qsTr("Results will appear from a committed local index.");
        case "off":
            return qsTr("Enable this source from Searchd Settings.");
        case "needs-folders":
            return qsTr("File and folder search needs at least one selected folder.");
        case "deleting":
            return qsTr("Stored local search data is being removed.");
        default:
            return qsTr("This source is not available right now.");
        }
    }

    function clampCurrentIndex() {
        if (root.effectiveCount <= 0) {
            resultView.currentIndex = -1;
            return;
        }
        const preferred = root.selectedResultIndex >= 0
            ? root.selectedResultIndex : Math.max(0, resultView.currentIndex);
        resultView.currentIndex = Math.min(
            root.effectiveCount - 1,
            preferred
        );
    }

    function focusSelection(reason) {
        if (!root.usable || !root.interactive || root.queryPending
                || root.effectiveCount <= 0)
            return false;
        root.clampCurrentIndex();
        return root.focusIndex(resultView.currentIndex, reason);
    }

    function focusIndex(index, reason) {
        if (index < 0 || index >= root.effectiveCount)
            return false;
        resultView.currentIndex = index;
        // Delegates outside the viewport may not exist until the view moves.
        resultView.positionViewAtIndex(index, ListView.Contain);
        resultView.forceLayout();
        const row = resultView.itemAtIndex(
            index
        ) as SearchResultRow;
        if (row) {
            root.selectionRequested(row.resultId, row.resultKind);
            row.forceActiveFocus(reason || Qt.TabFocusReason);
            return true;
        }
        resultView.forceActiveFocus(reason || Qt.TabFocusReason);
        return true;
    }

    function activateCurrent() {
        if (!root.usable || !root.interactive || root.queryPending
                || root.effectiveCount <= 0) {
            return;
        }
        root.clampCurrentIndex();
        const row = resultView.itemAtIndex(
            resultView.currentIndex
        ) as SearchResultRow;
        if (row && row.enabled && row.primaryActionId.length > 0) {
            root.activationRequested(
                row.resultId,
                row.resultKind,
                row.primaryActionId
            );
        }
    }

    objectName: "searchResultList-" + sourceId
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.List
    Accessible.name: qsTr("%1 results").arg(sourceTitle)

    onSelectedResultIndexChanged: root.clampCurrentIndex()
    onResultModelChanged: Qt.callLater(root.clampCurrentIndex)
    onMaxRowsChanged: Qt.callLater(root.clampCurrentIndex)
    Component.onCompleted: root.clampCurrentIndex()

    Rectangle {
        id: errorBanner

        objectName: root.objectName + "-error"
        x: 0
        y: 0
        width: parent.width
        height: visible ? 48 : 0
        visible: root.usable && root.statusMessage.length > 0
        radius: 13
        color: root.warningStatus
            ? ShellTheme.warningContainer : ShellTheme.errorContainer
        border.width: 1
        border.color: root.warningStatus
            ? ShellTheme.warningOutline : ShellTheme.errorOutline
        Accessible.role: Accessible.AlertMessage
        Accessible.name: qsTr("%1 search status").arg(root.sourceTitle)
        Accessible.description: root.statusMessage

        Text {
            font.family: ShellTheme.fontFamily
            anchors.fill: parent
            anchors.margins: 12
            text: root.statusMessage
            color: root.warningStatus
                ? ShellTheme.warningContainerForeground
                : ShellTheme.errorContainerForeground
            font.pixelSize: 12
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            textFormat: Text.PlainText
        }
    }

    ListView {
        id: resultView

        objectName: root.objectName + "-view"
        x: 0
        y: errorBanner.height > 0 ? errorBanner.height + 8 : 0
        width: parent.width
        height: Math.max(0, parent.height - y)
        clip: true
        spacing: 6
        model: root.resultModel
        currentIndex: root.effectiveCount > 0 ? 0 : -1
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        highlightMoveDuration: root.animationsEnabled ? 100 : 0
        highlightResizeDuration: 0
        visible: root.usable

        onCountChanged: Qt.callLater(root.clampCurrentIndex)

        Keys.onPressed: event => {
            let nextIndex = resultView.currentIndex;
            if (event.key === Qt.Key_Up) {
                --nextIndex;
            } else if (event.key === Qt.Key_Down) {
                ++nextIndex;
            } else if (event.key === Qt.Key_Home) {
                nextIndex = 0;
            } else if (event.key === Qt.Key_End) {
                nextIndex = root.effectiveCount - 1;
            } else if (event.key === Qt.Key_Return
                    || event.key === Qt.Key_Enter
                    || event.key === Qt.Key_Space) {
                root.activateCurrent();
                event.accepted = true;
                return;
            } else {
                return;
            }

            if (nextIndex < 0) {
                root.navigationBoundaryRequested(-1);
            } else if (nextIndex >= root.effectiveCount) {
                root.navigationBoundaryRequested(1);
            } else {
                root.focusIndex(nextIndex, Qt.TabFocusReason);
            }
            event.accepted = true;
        }

        ScrollBar.vertical: ScrollBar {
            policy: resultView.contentHeight > resultView.height
                ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

        delegate: SearchResultRow {
            id: resultRow

            required property int index

            width: resultView.width
            height: visible ? implicitHeight : 0
            visible: root.maxRows < 0 || index < root.maxRows
            selected: resultId === root.selectedResultId
                || (root.selectedResultId.length === 0
                    && index === resultView.currentIndex)
            busy: resultId === root.activationPendingResultId
                && resultId.length > 0
            interactive: root.interactive && root.usable
                && !root.queryPending
            animationsEnabled: root.animationsEnabled
            layoutDirection: root.layoutDirection

            onSelectionRequested: (selectedId, selectedKind) => {
                resultView.currentIndex = resultRow.index;
                root.selectionRequested(selectedId, selectedKind);
            }
            onActivationRequested: (selectedId, selectedKind, actionId) =>
                root.activationRequested(selectedId, selectedKind, actionId)
            onNavigationRequested: direction => {
                if (direction === -2) {
                    resultView.currentIndex = 0;
                } else if (direction === 2) {
                    resultView.currentIndex = root.effectiveCount - 1;
                } else {
                    const nextIndex = resultRow.index + direction;
                    if (nextIndex < 0 || nextIndex >= root.effectiveCount) {
                        root.navigationBoundaryRequested(direction);
                        return;
                    }
                    resultView.currentIndex = nextIndex;
                }
                root.focusIndex(resultView.currentIndex, Qt.TabFocusReason);
            }
        }
    }

    Item {
        id: statePane

        objectName: root.objectName + "-state"
        x: 0
        y: errorBanner.height > 0 ? errorBanner.height + 8 : 0
        width: parent.width
        height: Math.max(0, parent.height - y)
        visible: !root.usable || (root.effectiveCount === 0
            && !root.queryPending)
        Accessible.role: !root.usable && !root.busyStatus
            ? Accessible.AlertMessage : Accessible.StaticText
        Accessible.name: root.usable
            ? root.emptyTitle : root.statusTitle()
        Accessible.description: root.usable
            ? root.emptyDescription : root.statusDescription()

        Column {
            anchors.centerIn: parent
            width: Math.min(parent.width - 32, 430)
            spacing: 9

            LauncherBusyIndicator {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 38
                height: 38
                visible: root.busyStatus
                running: visible && root.animationsEnabled
                Accessible.ignored: true
            }

            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 48
                height: 48
                visible: !root.busyStatus
                radius: 15
                color: root.usable
                    ? ShellTheme.well : ShellTheme.infoContainer
                border.width: 1
                border.color: root.usable
                    ? ShellTheme.outline : ShellTheme.infoOutline

                Text {
                    font.family: ShellTheme.fontFamily
                    anchors.centerIn: parent
                    text: root.usable ? "⌕" : "i"
                    color: root.usable
                        ? ShellTheme.onSurfaceMuted
                        : ShellTheme.infoContainerForeground
                    font.pixelSize: 20
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                    Accessible.ignored: true
                }
            }

            Text {
                font.family: ShellTheme.fontFamily
                width: parent.width
                text: root.usable ? root.emptyTitle : root.statusTitle()
                color: ShellTheme.onSurface
                font.pixelSize: 17
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            Text {
                font.family: ShellTheme.fontFamily
                width: parent.width
                text: root.usable
                    ? root.emptyDescription : root.statusDescription()
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            AbstractButton {
                font.family: ShellTheme.fontFamily
                id: retryAction

                objectName: root.objectName + "-retry"
                anchors.horizontalCenter: parent.horizontalCenter
                width: 112
                height: 44
                visible: (!root.usable || root.errorText.length > 0)
                    && !root.busyStatus && !root.queryPending
                    && root.status !== "off"
                    && root.status !== "needs-folders"
                enabled: visible
                hoverEnabled: true
                focusPolicy: Qt.TabFocus

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Retry %1 search").arg(
                    root.sourceTitle
                )
                Accessible.onPressAction: root.retryRequested()

                onClicked: root.retryRequested()

                background: Rectangle {
                    radius: ControlMetrics.radius(height)
                    color: retryAction.down
                        ? ShellTheme.surfacePressed
                        : retryAction.hovered || retryAction.activeFocus
                            ? ShellTheme.neutralButtonHover
                            : ShellTheme.neutralButton
                    border.width: retryAction.activeFocus ? 2 : ControlMetrics.borderWidth
                    border.color: retryAction.activeFocus || (ControlMetrics.precise && retryAction.hovered)
                        ? ShellTheme.primary : ShellTheme.outline
                }

                contentItem: Text {
                    font.family: ShellTheme.fontFamily
                    text: qsTr("Retry")
                    color: ShellTheme.onSurface
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                }
            }
        }
    }

    Item {
        objectName: root.objectName + "-progress"
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.topMargin: 7
        anchors.rightMargin: 8
        width: progressRow.implicitWidth + 18
        height: 34
        visible: root.usable && root.queryPending
        z: 4
        Accessible.role: Accessible.Indicator
        Accessible.name: qsTr("Searching %1").arg(root.sourceTitle)

        Rectangle {
            anchors.fill: parent
            radius: 12
            color: ShellTheme.floating
            border.width: 1
            border.color: ShellTheme.outline
        }

        Row {
            id: progressRow

            anchors.centerIn: parent
            spacing: 7

            LauncherBusyIndicator {
                width: 18
                height: 18
                running: root.queryPending && root.animationsEnabled
            }

            Text {
                font.family: ShellTheme.fontFamily
                text: qsTr("Searching…")
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                textFormat: Text.PlainText
            }
        }
    }
}
