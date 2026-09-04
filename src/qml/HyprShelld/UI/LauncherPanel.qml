pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var categoryModel
    required property var applicationModel
    required property var actionModel
    required property bool shellBorderEnabled
    required property int shellBorderWidth

    property string selectedCategoryId: "all"
    property string selectedDesktopId: ""
    property int selectedApplicationIndex: -1
    property string filterText: ""
    property string catalogStatus: "initializing"
    property string catalogErrorCode: ""
    property bool queryPending: false
    property string queryErrorText: ""
    property bool actionsPending: false
    property string actionErrorText: ""
    property string activationPendingDesktopId: ""
    property string activationStatus: ""
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection

    signal filterRequested(string text)
    signal categoryRequested(string categoryId)
    signal selectionRequested(string desktopId)
    signal actionsRequested(string desktopId)
    signal activateRequested(string desktopId, string actionId)
    signal retryRequested()
    signal dismissRequested()

    // The component's size is the decorated outer box. Responsive layout and
    // content spacing are derived from the inset body so a wider border never
    // consumes the Launcher's established interior margins.
    readonly property int preferredBodyWidth: 780
    readonly property int preferredBodyHeight: 640
    readonly property int renderedBorderWidth: shellBorderEnabled
        ? Math.max(0, Math.min(20, shellBorderWidth)) : 0
    readonly property real renderedBodyWidth: Math.max(
        0,
        width - renderedBorderWidth * 2
    )
    readonly property real renderedBodyHeight: Math.max(
        0,
        height - renderedBorderWidth * 2
    )
    readonly property bool compact: renderedBodyWidth < 640
    readonly property bool shortLayout: renderedBodyHeight < 520
    readonly property int renderedBodyCornerRadius: compact ? 18 : 24
    readonly property int renderedOuterCornerRadius:
        renderedBodyCornerRadius + renderedBorderWidth
    readonly property bool catalogUsable:
        catalogStatus === "ready" || catalogStatus === "degraded"
    readonly property bool catalogUnavailable:
        catalogStatus !== "initializing" && !catalogUsable
    readonly property bool catalogRetryable:
        catalogErrorCode !== "generation-exhausted"
    readonly property string activationMessage:
        root.messageForActivationStatus(activationStatus)
    readonly property bool activationFailed: activationMessage.length > 0
    readonly property color warningForeground:
        ShellTheme.warningContainerForeground
    readonly property color errorForeground:
        ShellTheme.errorContainerForeground

    function messageForCatalogError(errorCode) {
        switch (errorCode) {
        case "source-unavailable":
            return qsTr("The application catalog source is unavailable.");
        case "invalid-catalog":
            return qsTr("The application catalog could not be read safely.");
        case "monitor-unavailable":
            return qsTr("Automatic application updates are unavailable.");
        case "generation-exhausted":
            return qsTr("The application catalog can no longer be updated safely.");
        case "":
            return qsTr("Applications are unavailable right now.");
        default:
            return qsTr("Applications could not be loaded safely.");
        }
    }

    function messageForActivationStatus(status) {
        switch (status) {
        case "":
        case "idle":
        case "pending":
        case "accepted":
        case "success":
            return "";
        case "stale-catalog":
            return qsTr("Applications changed before this request could be completed. Try again.");
        case "entry-unavailable":
            return qsTr("This application is no longer available.");
        case "action-unavailable":
            return qsTr("That application action is no longer available.");
        case "terminal-unavailable":
            return qsTr("A terminal application is required but is unavailable.");
        case "activation-context-unavailable":
            return qsTr("The desktop could not provide a safe activation context.");
        case "catalog-unavailable":
            return qsTr("The application catalog became unavailable.");
        case "launch-rejected":
            return qsTr("The application declined the launch request.");
        default:
            return qsTr("The application could not be opened.");
        }
    }

    function emptyTitle() {
        if (root.filterText.trim().length > 0)
            return qsTr("No matching applications");
        if (root.selectedCategoryId === "favorites")
            return qsTr("No favorite applications yet");
        if (root.selectedCategoryId !== "all")
            return qsTr("No applications in this category");
        return qsTr("No applications are available");
    }

    function emptyDescription() {
        if (root.filterText.trim().length > 0)
            return qsTr("Try another application name or clear the filter.");
        if (root.selectedCategoryId === "favorites")
            return qsTr("Favorite applications will appear here.");
        if (root.selectedCategoryId !== "all")
            return qsTr("Choose another category to keep browsing.");
        return qsTr("Install an application, then refresh the catalog.");
    }

    function focusFilter() {
        filterInput.forceActiveFocus(Qt.ShortcutFocusReason);
        filterInput.selectAll();
    }

    function focusApplications() {
        if (root.catalogUsable && !root.queryPending
                && applicationGrid.count > 0) {
            applicationGrid.focusSelection();
        }
    }

    function openActions(desktopId, applicationName) {
        if (!root.catalogUsable || root.queryPending)
            return;
        actionDrawer.desktopId = desktopId;
        actionDrawer.applicationName = applicationName;
        actionDrawer.expanded = true;
        root.actionsRequested(desktopId);
    }

    function closeActions() {
        if (!actionDrawer.expanded)
            return;
        actionDrawer.expanded = false;
        Qt.callLater(root.focusApplications);
    }

    function requestFilter(nextText) {
        if (actionDrawer.expanded)
            actionDrawer.expanded = false;
        root.filterRequested(nextText);
    }

    objectName: "launcherPanel"
    implicitWidth: preferredBodyWidth + renderedBorderWidth * 2
    implicitHeight: preferredBodyHeight + renderedBorderWidth * 2
    focus: true
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Launchd application launcher")

    onSelectedDesktopIdChanged: {
        if (actionDrawer.expanded
                && actionDrawer.desktopId !== selectedDesktopId) {
            actionDrawer.expanded = false;
        }
    }

    onCatalogStatusChanged: {
        if (!catalogUsable)
            actionDrawer.expanded = false;
    }

    onQueryPendingChanged: {
        if (queryPending)
            actionDrawer.expanded = false;
    }

    Component.onCompleted: Qt.callLater(root.focusFilter)

    Keys.onPressed: event => {
        if ((event.modifiers & Qt.ControlModifier)
                && event.key === Qt.Key_F) {
            root.focusFilter();
            event.accepted = true;
        } else if (event.key === Qt.Key_Escape) {
            if (actionDrawer.expanded)
                root.closeActions();
            else
                root.dismissRequested();
            event.accepted = true;
        }
    }

    Rectangle {
        id: borderFrame

        objectName: "launcherBorderFrame"
        anchors.fill: parent
        visible: root.renderedBorderWidth > 0
        radius: root.renderedOuterCornerRadius
        color: ShellTheme.shellBorder

        Behavior on color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
                easing.type: Easing.OutCubic
            }
        }
    }

    Rectangle {
        id: panelBody

        objectName: "launcherBody"
        anchors.fill: parent
        anchors.margins: root.renderedBorderWidth
        radius: root.renderedBodyCornerRadius
        color: ShellTheme.floating

        Behavior on color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
                easing.type: Easing.OutCubic
            }
        }

        Item {
            id: content

            objectName: "launcherContent"
            anchors.fill: parent
            anchors.margins: root.compact ? 12 : 20

        Item {
            id: titleRow

            x: 0
            y: 0
            width: parent.width
            height: 40

            Column {
                anchors.left: parent.left
                anchors.right: closeButton.left
                anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 0

                Text {
                    width: parent.width
                    text: qsTr("Launchd")
                    color: ShellTheme.onSurface
                    font.pixelSize: 22
                    font.weight: Font.Bold
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.Heading
                }

                Text {
                    width: parent.width
                    visible: !root.shortLayout
                    text: qsTr("Applications")
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 11
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }
            }

            AbstractButton {
                id: closeButton

                objectName: "launcherCloseButton"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 44
                height: 44
                focusPolicy: Qt.TabFocus
                hoverEnabled: true

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close Launchd")
                Accessible.onPressAction: root.dismissRequested()

                onClicked: root.dismissRequested()

                background: Rectangle {
                    radius: 13
                    color: closeButton.down
                        ? ShellTheme.surfacePressed
                        : closeButton.hovered || closeButton.activeFocus
                            ? ShellTheme.surfaceHover : "transparent"
                    border.width: closeButton.activeFocus ? 2 : 0
                    border.color: ShellTheme.primary
                }

                contentItem: Text {
                    text: "×"
                    color: ShellTheme.onSurface
                    font.pixelSize: 22
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                }
            }
        }

        TextField {
            id: filterInput

            objectName: "launcherFilterInput"
            x: 0
            y: titleRow.y + titleRow.height + 8
            width: parent.width
            height: 48
            leftPadding: 16
            rightPadding: filterClearButton.visible ? 52 : 16
            text: root.filterText
            placeholderText: qsTr("Filter applications")
            color: ShellTheme.onSurface
            placeholderTextColor: ShellTheme.onSurfaceMuted
            selectionColor: ShellTheme.primary
            selectedTextColor: ShellTheme.primaryForeground
            font.pixelSize: 15
            selectByMouse: true
            persistentSelection: true
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Filter applications")
            Accessible.description: qsTr("Type to filter the current application category.")

            onTextEdited: root.requestFilter(text)

            Keys.onPressed: event => {
                if (event.key === Qt.Key_Down) {
                    root.focusApplications();
                    event.accepted = true;
                } else if ((event.key === Qt.Key_Return
                        || event.key === Qt.Key_Enter)
                        && root.catalogUsable && !root.queryPending) {
                    applicationGrid.activateCurrent();
                    event.accepted = true;
                } else if (event.key === Qt.Key_Escape) {
                    if (actionDrawer.expanded)
                        root.closeActions();
                    else
                        root.dismissRequested();
                    event.accepted = true;
                }
            }

            background: Rectangle {
                radius: 14
                color: ShellTheme.well
                border.width: filterInput.activeFocus ? 2 : 1
                border.color: filterInput.activeFocus
                    ? ShellTheme.primary : ShellTheme.outline

                Behavior on border.color {
                    ColorAnimation {
                        duration: root.animationsEnabled
                            ? ShellTheme.transitionDuration : 0
                    }
                }
            }

            AbstractButton {
                id: filterClearButton

                anchors.right: parent.right
                anchors.rightMargin: 2
                anchors.verticalCenter: parent.verticalCenter
                width: 44
                height: 44
                visible: filterInput.text.length > 0
                focusPolicy: Qt.TabFocus
                hoverEnabled: true

                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Clear application filter")
                Accessible.onPressAction: root.requestFilter("")

                onClicked: {
                    root.requestFilter("");
                    filterInput.forceActiveFocus(Qt.MouseFocusReason);
                }

                background: Rectangle {
                    radius: 12
                    color: filterClearButton.down
                        ? ShellTheme.surfacePressed
                        : filterClearButton.hovered
                            || filterClearButton.activeFocus
                            ? ShellTheme.surfaceHover : "transparent"
                    border.width: filterClearButton.activeFocus ? 2 : 0
                    border.color: ShellTheme.primary
                }

                contentItem: Text {
                    text: "×"
                    color: ShellTheme.onSurfaceMuted
                    font.pixelSize: 18
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                }
            }
        }

        Rectangle {
            id: statusBanner

            objectName: "launcherStatusBanner"
            x: 0
            y: filterInput.y + filterInput.height + 8
            width: parent.width
            height: visible ? 52 : 0
            visible: root.catalogStatus === "degraded"
            radius: 13
            color: ShellTheme.warningContainer
            border.width: 1
            border.color: ShellTheme.warningOutline
            Accessible.role: Accessible.AlertMessage
            Accessible.name: qsTr("Application catalog warning")
            Accessible.description: root.messageForCatalogError(
                root.catalogErrorCode
            )

            Text {
                anchors.left: parent.left
                anchors.leftMargin: 14
                anchors.right: parent.right
                anchors.rightMargin: 128
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Showing the last available catalog. %1").arg(
                    root.messageForCatalogError(root.catalogErrorCode)
                )
                color: root.warningForeground
                font.pixelSize: 12
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }

        Rectangle {
            id: activationAlert

            objectName: "launcherActivationAlert"
            x: 0
            y: statusBanner.visible
                ? statusBanner.y + statusBanner.height + 8
                : filterInput.y + filterInput.height + 8
            width: parent.width
            height: visible ? 48 : 0
            visible: root.activationFailed
            radius: 13
            color: ShellTheme.errorContainer
            border.width: 1
            border.color: ShellTheme.errorOutline
            Accessible.role: Accessible.AlertMessage
            Accessible.name: qsTr("Application launch failed")
            Accessible.description: root.activationMessage

            Text {
                anchors.fill: parent
                anchors.margins: 12
                text: root.activationMessage
                color: root.errorForeground
                font.pixelSize: 12
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }

        Rectangle {
            id: queryAlert

            objectName: "launcherQueryAlert"
            x: 0
            y: activationAlert.visible
                ? activationAlert.y + activationAlert.height + 8
                : statusBanner.visible
                    ? statusBanner.y + statusBanner.height + 8
                    : filterInput.y + filterInput.height + 8
            width: parent.width
            height: visible ? 48 : 0
            visible: root.queryErrorText.length > 0
            radius: 13
            color: ShellTheme.errorContainer
            border.width: 1
            border.color: ShellTheme.errorOutline
            Accessible.role: Accessible.AlertMessage
            Accessible.name: qsTr("Application filter failed")
            Accessible.description: root.queryErrorText

            Text {
                anchors.fill: parent
                anchors.margins: 12
                text: root.queryErrorText
                color: root.errorForeground
                font.pixelSize: 12
                verticalAlignment: Text.AlignVCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }
        }

        Item {
            id: body

            readonly property real proposedY: queryAlert.visible
                ? queryAlert.y + queryAlert.height + 8
                : activationAlert.visible
                ? activationAlert.y + activationAlert.height + 8
                : statusBanner.visible
                    ? statusBanner.y + statusBanner.height + 8
                    : filterInput.y + filterInput.height + 10

            x: 0
            y: proposedY
            width: parent.width
            height: Math.max(
                0,
                (actionDrawer.expanded
                    ? actionDrawer.y - 8 : parent.height) - y
            )
            clip: true

            LauncherCategoryPicker {
                id: categoryPicker

                categoryModel: root.categoryModel
                selectedCategoryId: root.selectedCategoryId
                compact: root.compact
                interactive: root.catalogUsable
                animationsEnabled: root.animationsEnabled
                layoutDirection: root.layoutDirection
                x: root.compact || root.layoutDirection !== Qt.RightToLeft
                    ? 0 : body.width - width
                y: 0
                width: root.compact ? body.width : 176
                height: root.compact ? 48 : body.height
                visible: root.catalogUsable

                onCategoryRequested: categoryId => {
                    if (actionDrawer.expanded)
                        actionDrawer.expanded = false;
                    root.categoryRequested(categoryId);
                }
            }

            LauncherApplicationGrid {
                id: applicationGrid

                applicationModel: root.applicationModel
                selectedDesktopId: root.selectedDesktopId
                selectedApplicationIndex: root.selectedApplicationIndex
                activationPendingDesktopId:
                    root.activationPendingDesktopId
                interactive: root.catalogUsable && !root.queryPending
                animationsEnabled: root.animationsEnabled
                layoutDirection: root.layoutDirection
                x: root.compact
                    ? 0
                    : root.layoutDirection === Qt.RightToLeft
                        ? 0 : categoryPicker.width + 12
                y: root.compact ? categoryPicker.height + 10 : 0
                width: root.compact
                    ? body.width : Math.max(0, body.width - 188)
                height: root.compact
                    ? Math.max(0, body.height - categoryPicker.height - 10)
                    : body.height
                visible: root.catalogUsable

                onSelectionRequested: desktopId =>
                    root.selectionRequested(desktopId)
                onActivateRequested: desktopId =>
                    root.activateRequested(desktopId, "")
                onActionsRequested: (desktopId, applicationName) =>
                    root.openActions(desktopId, applicationName)
            }

            Item {
                id: queryProgress

                objectName: "launcherQueryProgress"
                anchors.top: applicationGrid.top
                anchors.right: applicationGrid.right
                anchors.topMargin: 6
                anchors.rightMargin: 8
                width: queryProgressRow.implicitWidth + 18
                height: 34
                visible: root.catalogUsable && root.queryPending
                z: 4
                Accessible.role: Accessible.Indicator
                Accessible.name: qsTr("Filtering applications")

                Rectangle {
                    anchors.fill: parent
                    radius: 12
                    color: ShellTheme.floating
                    border.width: 1
                    border.color: ShellTheme.outline
                }

                Row {
                    id: queryProgressRow

                    anchors.centerIn: parent
                    spacing: 7

                    BusyIndicator {
                        width: 18
                        height: 18
                        running: root.queryPending
                            && root.animationsEnabled
                    }

                    Text {
                        text: qsTr("Filtering…")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 11
                        textFormat: Text.PlainText
                    }
                }
            }

            Item {
                id: emptyState

                objectName: "launcherEmptyState"
                x: applicationGrid.x
                y: applicationGrid.y
                width: applicationGrid.width
                height: applicationGrid.height
                visible: root.catalogUsable && !root.queryPending
                    && applicationGrid.count === 0
                Accessible.role: Accessible.StaticText
                Accessible.name: root.emptyTitle()
                Accessible.description: root.emptyDescription()

                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 380)
                    spacing: 7

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 54
                        height: 54
                        radius: 18
                        color: ShellTheme.well
                        border.width: 1
                        border.color: ShellTheme.outline

                        Text {
                            anchors.centerIn: parent
                            text: root.filterText.trim().length > 0
                                ? "⌕" : "▦"
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 24
                            textFormat: Text.PlainText
                            Accessible.ignored: true
                        }
                    }

                    Text {
                        width: parent.width
                        text: root.emptyTitle()
                        color: ShellTheme.onSurface
                        font.pixelSize: 17
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }

                    Text {
                        width: parent.width
                        text: root.emptyDescription()
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                }
            }

            Item {
                id: statusPane

                objectName: "launcherStatusPane"
                anchors.fill: parent
                visible: !root.catalogUsable
                Accessible.role: root.catalogUnavailable
                    ? Accessible.AlertMessage : Accessible.StaticText
                Accessible.name: root.catalogStatus === "initializing"
                    ? qsTr("Loading applications")
                    : qsTr("Applications unavailable")
                Accessible.description: root.catalogUnavailable
                    ? root.messageForCatalogError(root.catalogErrorCode)
                    : qsTr("Reading the installed application catalog.")

                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: Math.max(10, parent.height / 2 - height / 2 - 20)
                    width: Math.min(parent.width - 32, 420)
                    spacing: 10

                    BusyIndicator {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 42
                        height: 42
                        running: root.catalogStatus === "initializing"
                            && root.animationsEnabled
                        visible: root.catalogStatus === "initializing"
                        Accessible.ignored: true
                    }

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 52
                        height: 52
                        radius: 17
                        visible: root.catalogUnavailable
                        color: ShellTheme.errorContainer
                        border.width: 1
                        border.color: ShellTheme.errorOutline

                        Text {
                            anchors.centerIn: parent
                            text: "!"
                            color: root.errorForeground
                            font.pixelSize: 24
                            font.weight: Font.Bold
                            textFormat: Text.PlainText
                            Accessible.ignored: true
                        }
                    }

                    Text {
                        width: parent.width
                        text: root.catalogStatus === "initializing"
                            ? qsTr("Loading applications…")
                            : qsTr("Applications unavailable")
                        color: ShellTheme.onSurface
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }

                    Text {
                        width: parent.width
                        text: root.catalogStatus === "initializing"
                            ? qsTr("Reading the installed application catalog.")
                            : root.messageForCatalogError(
                                root.catalogErrorCode
                            )
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }

                    Grid {
                        anchors.horizontalCenter: parent.horizontalCenter
                        columns: 4
                        spacing: 7
                        visible: root.catalogStatus === "initializing"

                        Repeater {
                            model: 8

                            Rectangle {
                                id: loadingTile

                                required property int index

                                width: 46
                                height: 36
                                radius: 10
                                color: ShellTheme.card
                                border.width: 1
                                border.color: ShellTheme.outline

                                SequentialAnimation on opacity {
                                    running: root.catalogStatus
                                        === "initializing"
                                        && root.animationsEnabled
                                    loops: Animation.Infinite
                                    PauseAnimation {
                                        duration: loadingTile.index * 45
                                    }
                                    NumberAnimation {
                                        to: 0.35
                                        duration: 420
                                    }
                                    NumberAnimation {
                                        to: 1
                                        duration: 420
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        LauncherActionDrawer {
            id: actionDrawer

            actionModel: root.actionModel
            pending: root.actionsPending
            activationPending: root.activationPendingDesktopId
                === desktopId && desktopId.length > 0
            errorText: root.actionErrorText
            compact: root.compact
            animationsEnabled: root.animationsEnabled
            layoutDirection: root.layoutDirection
            x: 0
            y: parent.height - height
            width: parent.width
            height: implicitHeight
            z: 6

            onActivationRequested: (desktopId, actionId) =>
                root.activateRequested(desktopId, actionId)
            onCloseRequested: root.closeActions()
        }

        AbstractButton {
            id: retryButton

            objectName: "launcherRetryButton"
            width: 112
            height: 44
            x: root.catalogStatus === "degraded"
                ? root.layoutDirection === Qt.RightToLeft
                    ? statusBanner.x + 5
                    : statusBanner.x + statusBanner.width - width - 5
                : (parent.width - width) / 2
            y: root.catalogStatus === "degraded"
                ? statusBanner.y + (statusBanner.height - height) / 2
                : body.y + body.height / 2 + 66
            visible: (root.catalogStatus === "degraded"
                || root.catalogUnavailable) && root.catalogRetryable
            enabled: visible
            hoverEnabled: true
            focusPolicy: Qt.TabFocus
            z: 8

            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Retry loading applications")
            Accessible.onPressAction: root.retryRequested()

            onClicked: root.retryRequested()

            background: Rectangle {
                radius: 12
                color: retryButton.down
                    ? ShellTheme.surfacePressed
                    : retryButton.hovered || retryButton.activeFocus
                        ? ShellTheme.neutralButtonHover
                        : root.catalogStatus === "degraded"
                            ? ShellTheme.warningContainer
                            : ShellTheme.neutralButton
                border.width: retryButton.activeFocus ? 2 : 1
                border.color: retryButton.activeFocus
                    ? ShellTheme.primary
                    : root.catalogStatus === "degraded"
                        ? ShellTheme.warningOutline : ShellTheme.outline
            }

            contentItem: Text {
                text: qsTr("Retry")
                color: root.catalogStatus === "degraded"
                    ? root.warningForeground : ShellTheme.onSurface
                font.pixelSize: 13
                font.weight: Font.DemiBold
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                textFormat: Text.PlainText
            }
        }
    }
}
}
