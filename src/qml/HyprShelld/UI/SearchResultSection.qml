pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var resultModel
    required property string sectionId
    required property string title

    property string selectedResultId: ""
    property string activationPendingResultId: ""
    property string status: "ready"
    property bool queryPending: false
    property string errorText: ""
    property string emptyText: qsTr("No matches")
    property bool interactive: true
    property bool retainedResultsAvailable: false
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection
    property int maxRows: 3
    property int currentIndex: 0

    readonly property bool usable: status === "ready"
        || status === "degraded"
        || status === "partial"
        || status === "changes-delayed"
        || (retainedResultsAvailable
            && (status === "updating" || status === "failed"))
    readonly property int effectiveCount: Math.min(
        Math.max(0, maxRows),
        resultRepeater.count
    )
    readonly property string stateText: {
        if (queryPending)
            return qsTr("Searching…");
        if (errorText.length > 0)
            return errorText;
        switch (status) {
        case "initializing":
        case "loading": return qsTr("Loading…");
        case "building": return qsTr("Building the local index…");
        case "updating": return retainedResultsAvailable
            ? qsTr("Updating; saved results available")
            : qsTr("Updating the local index…");
        case "changes-delayed": return effectiveCount > 0
            ? qsTr("Changes may be delayed") : qsTr("Changes may be delayed.");
        case "partial": return effectiveCount > 0
            ? qsTr("Some results unavailable") : qsTr("Some results are unavailable.");
        case "degraded": return effectiveCount > 0
            ? qsTr("Using available results") : qsTr("Results are temporarily limited.");
        case "off": return qsTr("Disabled in Searchd Settings");
        case "needs-folders": return qsTr("Choose folders in Searchd Settings");
        case "failed": return retainedResultsAvailable
            ? qsTr("Update failed; showing saved results")
            : qsTr("This source could not be searched.");
        default: return effectiveCount > 0 ? "" : root.emptyText;
        }
    }
    readonly property bool showStateRow: effectiveCount === 0
    readonly property bool showHeaderState: effectiveCount > 0
        && stateText.length > 0

    signal selectionRequested(string resultId, string resultKind)
    signal activationRequested(
        string resultId,
        string resultKind,
        string actionId
    )
    signal navigationBoundaryRequested(string sectionId, int direction)
    signal retryRequested(string sectionId)

    function clampCurrentIndex() {
        currentIndex = effectiveCount > 0
            ? Math.max(0, Math.min(effectiveCount - 1, currentIndex)) : -1;
    }

    function rowAt(rowIndex) {
        return rowIndex >= 0 && rowIndex < effectiveCount
            ? resultRepeater.itemAt(rowIndex) : null;
    }

    function focusFirst(reason) {
        if (!usable || !interactive || queryPending || effectiveCount <= 0)
            return false;
        currentIndex = 0;
        const row = rowAt(0);
        if (!row)
            return false;
        row.forceActiveFocus(reason || Qt.TabFocusReason);
        return true;
    }

    function focusLast(reason) {
        if (!usable || !interactive || queryPending || effectiveCount <= 0)
            return false;
        currentIndex = effectiveCount - 1;
        const row = rowAt(currentIndex);
        if (!row)
            return false;
        row.forceActiveFocus(reason || Qt.TabFocusReason);
        return true;
    }

    function moveFrom(rowIndex, direction) {
        if (direction === -2) {
            focusFirst(Qt.TabFocusReason);
            return;
        }
        if (direction === 2) {
            focusLast(Qt.TabFocusReason);
            return;
        }
        const nextIndex = rowIndex + direction;
        if (nextIndex < 0 || nextIndex >= effectiveCount) {
            root.navigationBoundaryRequested(root.sectionId, direction);
            return;
        }
        currentIndex = nextIndex;
        const row = rowAt(nextIndex);
        if (row)
            row.forceActiveFocus(Qt.TabFocusReason);
    }

    objectName: "searchResultSection-" + sectionId
    implicitWidth: 620
    implicitHeight: sectionColumn.implicitHeight
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("%1 results").arg(title)
    Accessible.description: stateText

    onEffectiveCountChanged: root.clampCurrentIndex()
    Component.onCompleted: root.clampCurrentIndex()

    Column {
        id: sectionColumn

        width: parent.width
        spacing: 6

        Item {
            width: parent.width
            height: 28

            Text {
                font.family: ShellTheme.fontFamily
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                text: root.title
                color: ShellTheme.onSurface
                font.pixelSize: 13
                font.weight: Font.Bold
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
            }

            Row {
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 7
                visible: root.showHeaderState

                LauncherBusyIndicator {
                    id: stateBusy

                    width: 18
                    height: 18
                    visible: root.queryPending
                    running: visible && root.animationsEnabled
                    Accessible.ignored: true
                }

                Text {
                    font.family: ShellTheme.fontFamily
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.stateText
                    color: root.errorText.length > 0
                        ? ShellTheme.error
                        : root.status === "degraded"
                            || root.status === "partial"
                            || root.status === "changes-delayed"
                            ? ShellTheme.warning : ShellTheme.onSurfaceMuted
                    font.pixelSize: 10
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }
            }
        }

        Repeater {
            id: resultRepeater

            model: root.resultModel

            delegate: SearchResultRow {
                id: resultRow

                required property int index

                width: sectionColumn.width
                height: visible ? implicitHeight : 0
                visible: index < root.maxRows
                selected: resultId === root.selectedResultId
                    || (root.selectedResultId.length === 0
                        && index === root.currentIndex && activeFocus)
                busy: resultId === root.activationPendingResultId
                    && resultId.length > 0
                interactive: root.interactive && root.usable
                    && !root.queryPending
                animationsEnabled: root.animationsEnabled
                layoutDirection: root.layoutDirection

                onSelectionRequested: (selectedId, selectedKind) => {
                    root.currentIndex = resultRow.index;
                    root.selectionRequested(selectedId, selectedKind);
                }
                onActivationRequested: (selectedId, selectedKind, actionId) =>
                    root.activationRequested(
                        selectedId,
                        selectedKind,
                        actionId
                    )
                onNavigationRequested: direction =>
                    root.moveFrom(resultRow.index, direction)
            }
        }

        Rectangle {
            objectName: root.objectName + "-state"
            width: parent.width
            height: visible ? 48 : 0
            visible: root.showStateRow
            radius: 13
            color: root.errorText.length > 0 || root.status === "failed"
                ? ShellTheme.errorContainer : ShellTheme.well
            border.width: 1
            border.color: root.errorText.length > 0
                || root.status === "failed"
                ? ShellTheme.errorOutline : ShellTheme.outline
            Accessible.role: root.errorText.length > 0
                || root.status === "failed"
                ? Accessible.AlertMessage : Accessible.StaticText
            Accessible.name: root.title
            Accessible.description: root.stateText

            Row {
                anchors.fill: parent
                anchors.leftMargin: 14
                anchors.rightMargin: 8
                spacing: 8

                LauncherBusyIndicator {
                    id: stateRowBusy

                    anchors.verticalCenter: parent.verticalCenter
                    width: 20
                    height: 20
                    visible: root.queryPending
                        || root.status === "initializing"
                        || root.status === "loading"
                        || root.status === "building"
                        || root.status === "updating"
                    running: visible && root.animationsEnabled
                    Accessible.ignored: true
                }

                Text {
                    font.family: ShellTheme.fontFamily
                    width: Math.max(
                        0,
                        parent.width
                            - (stateRowBusy.visible
                                ? stateRowBusy.width + parent.spacing : 0)
                            - (retryButton.visible
                                ? retryButton.width + parent.spacing : 0)
                    )
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.stateText
                    color: root.errorText.length > 0
                        || root.status === "failed"
                        ? ShellTheme.errorContainerForeground
                        : ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }

                AbstractButton {
                    font.family: ShellTheme.fontFamily
                    id: retryButton

                    objectName: root.objectName + "-retry"
                    anchors.verticalCenter: parent.verticalCenter
                    width: visible ? 72 : 0
                    height: 40
                    visible: (root.status === "failed"
                        || root.status === "unavailable"
                        || root.errorText.length > 0)
                        && !root.queryPending
                        && root.status !== "off"
                        && root.status !== "needs-folders"
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Retry %1 search").arg(root.title)
                    Accessible.onPressAction:
                        root.retryRequested(root.sectionId)

                    onClicked: root.retryRequested(root.sectionId)

                    background: Rectangle {
                        radius: ControlMetrics.radius(height)
                        color: retryButton.down
                            ? ShellTheme.surfacePressed
                            : retryButton.hovered || retryButton.activeFocus
                                ? ShellTheme.neutralButtonHover
                                : ShellTheme.neutralButton
                        border.width: retryButton.activeFocus ? 2 : ControlMetrics.borderWidth
                        border.color: retryButton.activeFocus || (ControlMetrics.precise && retryButton.hovered)
                            ? ShellTheme.primary : ShellTheme.outline
                    }

                    contentItem: Text {
                        font.family: ShellTheme.fontFamily
                        text: qsTr("Retry")
                        color: ShellTheme.onSurface
                        font.pixelSize: 11
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }
}
