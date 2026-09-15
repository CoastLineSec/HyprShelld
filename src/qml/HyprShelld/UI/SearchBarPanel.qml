pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls

FocusScope {
    id: root

    required property var applicationModel
    required property var fileModel
    required property var folderModel
    required property var webModel
    required property bool shellBorderEnabled
    required property int shellBorderWidth

    property string queryText: ""
    property string selectedResultId: ""
    property string selectedResultKind: ""
    property string activationPendingResultId: ""
    property bool applicationResultsEnabled: true
    property bool fileResultsEnabled: false
    property bool folderResultsEnabled: false
    property bool webResultsEnabled: true
    property string applicationStatus: "ready"
    property string fileStatus: "off"
    property string folderStatus: "off"
    property string webStatus: "ready"
    property bool applicationQueryPending: false
    property bool fileQueryPending: false
    property bool folderQueryPending: false
    property bool webQueryPending: false
    property string applicationErrorText: ""
    property string fileErrorText: ""
    property string folderErrorText: ""
    property string webErrorText: ""
    property string activationErrorText: ""
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection

    readonly property int preferredBodyWidth: 720
    readonly property int preferredBodyHeight: 500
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
    readonly property bool compact: renderedBodyWidth < 560
    readonly property int renderedBodyCornerRadius: compact ? 18 : 24
    readonly property int renderedOuterCornerRadius:
        renderedBodyCornerRadius + renderedBorderWidth
    readonly property int motionDuration: animationsEnabled
        ? ShellTheme.transitionDuration : 0
    readonly property bool hasQuery: queryText.trim().length > 0
    readonly property var providerOrder: [
        "applications",
        "files",
        "folders",
        "web"
    ]

    signal queryRequested(string text)
    signal resultSelectionRequested(string resultId, string resultKind)
    signal resultActivationRequested(
        string resultId,
        string resultKind,
        string actionId
    )
    signal providerRetryRequested(string providerId)
    signal dismissRequested()

    function focusQuery() {
        queryInput.forceActiveFocus(Qt.ShortcutFocusReason);
        queryInput.selectAll();
    }

    function orderedSections() {
        return [
            applicationSection,
            fileSection,
            folderSection,
            webSection
        ];
    }

    function focusFirstAvailable() {
        const sections = root.orderedSections();
        for (let index = 0; index < sections.length; ++index) {
            const section = sections[index];
            if (section.visible && section.focusFirst(Qt.TabFocusReason)) {
                resultsFlickable.ensureItemVisible(section);
                return true;
            }
        }
        return false;
    }

    function focusAdjacentSection(sectionId, direction) {
        const sections = root.orderedSections();
        let currentIndex = -1;
        for (let index = 0; index < sections.length; ++index) {
            if (sections[index].sectionId === sectionId) {
                currentIndex = index;
                break;
            }
        }
        if (currentIndex < 0)
            return;
        for (let index = currentIndex + direction;
                index >= 0 && index < sections.length;
                index += direction) {
            const section = sections[index];
            const focused = direction < 0
                ? section.visible && section.focusLast(Qt.TabFocusReason)
                : section.visible && section.focusFirst(Qt.TabFocusReason);
            if (focused) {
                resultsFlickable.ensureItemVisible(section);
                return;
            }
        }
        if (direction < 0)
            root.focusQuery();
    }

    function activateFirstAvailable() {
        const sections = root.orderedSections();
        for (let index = 0; index < sections.length; ++index) {
            const section = sections[index];
            if (!section.visible)
                continue;
            // Enter in the query field follows provider order, including an
            // unfinished earlier provider. It never queues later activation.
            if (section.queryPending)
                return false;
            if (section.effectiveCount <= 0 || !section.usable) {
                continue;
            }
            const row = section.rowAt(0);
            if (row && !row.enabled)
                return false;
            if (row && row.primaryActionId.length > 0) {
                root.resultActivationRequested(
                    row.resultId,
                    row.resultKind,
                    row.primaryActionId
                );
                return true;
            }
        }
        return false;
    }

    objectName: "searchBarPanel"
    implicitWidth: preferredBodyWidth + renderedBorderWidth * 2
    implicitHeight: preferredBodyHeight + renderedBorderWidth * 2
    focus: true
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Searchd Search bar")
    Accessible.description: qsTr(
        "Results are grouped as Applications, Files, Folders, then Web."
    )

    Component.onCompleted: Qt.callLater(root.focusQuery)

    Keys.onPressed: event => {
        if ((event.modifiers & Qt.ControlModifier)
                && event.key === Qt.Key_F) {
            root.focusQuery();
            event.accepted = true;
        } else if (event.key === Qt.Key_Escape) {
            root.dismissRequested();
            event.accepted = true;
        }
    }

    Rectangle {
        id: borderFrame

        objectName: "searchBarBorderFrame"
        anchors.fill: parent
        visible: root.renderedBorderWidth > 0
        radius: root.renderedOuterCornerRadius
        color: ShellTheme.shellBorder

        Behavior on color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: root.motionDuration
                easing.type: Easing.OutCubic
            }
        }
    }

    Rectangle {
        id: panelBody

        objectName: "searchBarBody"
        anchors.fill: parent
        anchors.margins: root.renderedBorderWidth
        radius: root.renderedBodyCornerRadius
        color: ShellTheme.floating

        Behavior on color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: root.motionDuration
                easing.type: Easing.OutCubic
            }
        }

        Item {
            id: content

            objectName: "searchBarContent"
            anchors.fill: parent
            anchors.margins: root.compact ? 12 : 16

            TextField {
                font.family: ShellTheme.fontFamily
                id: queryInput

                objectName: "searchBarQueryInput"
                x: 0
                y: 0
                width: parent.width
                height: 56
                leftPadding: 50
                rightPadding: clearButton.visible ? 52 : 16
                text: root.queryText
                placeholderText: qsTr(
                    "Search applications, files, folders, and the web"
                )
                color: ShellTheme.onSurface
                placeholderTextColor: ShellTheme.onSurfaceMuted
                selectionColor: ShellTheme.primary
                selectedTextColor: ShellTheme.primaryForeground
                font.pixelSize: root.compact ? 14 : 16
                selectByMouse: true
                persistentSelection: true

                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Search")
                Accessible.description: qsTr(
                    "Typing searches enabled local sources. Web search opens only when its result is activated."
                )

                onTextEdited: root.queryRequested(text)

                Keys.onPressed: event => {
                    if (event.key === Qt.Key_Down) {
                        root.focusFirstAvailable();
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Return
                            || event.key === Qt.Key_Enter) {
                        root.activateFirstAvailable();
                        event.accepted = true;
                    } else if (event.key === Qt.Key_Escape) {
                        root.dismissRequested();
                        event.accepted = true;
                    }
                }

                background: Rectangle {
                    radius: 16
                    color: ShellTheme.well
                    border.width: queryInput.activeFocus ? 2 : 1
                    border.color: queryInput.activeFocus
                        ? ShellTheme.primary : ShellTheme.outline

                    Behavior on border.color {
                        enabled: root.animationsEnabled

                        ColorAnimation { duration: root.motionDuration }
                    }
                }

                Text {
                    font.family: ShellTheme.fontFamily
                    anchors.left: parent.left
                    anchors.leftMargin: 17
                    anchors.verticalCenter: parent.verticalCenter
                    text: "⌕"
                    color: queryInput.activeFocus
                        ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                    font.pixelSize: 24
                    textFormat: Text.PlainText
                    Accessible.ignored: true
                }

                AbstractButton {
                    font.family: ShellTheme.fontFamily
                    id: clearButton

                    objectName: "searchBarClearButton"
                    anchors.right: parent.right
                    anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    width: 44
                    height: 44
                    visible: queryInput.text.length > 0
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus

                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Clear search")
                    Accessible.onPressAction: clearButton.clicked()

                    onClicked: {
                        root.queryRequested("");
                        queryInput.forceActiveFocus(Qt.MouseFocusReason);
                    }

                    background: Rectangle {
                        radius: 12
                        color: clearButton.down
                            ? ShellTheme.surfacePressed
                            : clearButton.hovered || clearButton.activeFocus
                                ? ShellTheme.surfaceHover : "transparent"
                        border.width: clearButton.activeFocus ? 2 : 0
                        border.color: ShellTheme.primary
                    }

                    contentItem: Text {
                        font.family: ShellTheme.fontFamily
                        text: "×"
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 18
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                    }
                }
            }

            Flickable {
                id: resultsFlickable

                function ensureItemVisible(item) {
                    if (!item)
                        return;
                    const mapped = item.mapToItem(resultsColumn, 0, 0);
                    const top = mapped.y;
                    const bottom = top + item.height;
                    if (top < contentY)
                        contentY = top;
                    else if (bottom > contentY + height)
                        contentY = bottom - height;
                }

                objectName: "searchBarResults"
                x: 0
                y: activationAlert.visible
                    ? activationAlert.y + activationAlert.height + 8
                    : queryInput.height + 10
                width: parent.width
                height: Math.max(0, parent.height - y)
                contentWidth: width
                contentHeight: resultsColumn.implicitHeight
                clip: true
                interactive: contentHeight > height
                boundsBehavior: Flickable.StopAtBounds
                flickableDirection: Flickable.VerticalFlick
                visible: root.hasQuery

                ScrollBar.vertical: ScrollBar {
                    policy: resultsFlickable.contentHeight
                        > resultsFlickable.height
                        ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
                }

                Column {
                    id: resultsColumn

                    width: resultsFlickable.width
                    spacing: 10

                    SearchResultSection {
                        id: applicationSection

                        resultModel: root.applicationModel
                        sectionId: "applications"
                        title: qsTr("Applications")
                        selectedResultId: root.selectedResultKind
                            === "application" ? root.selectedResultId : ""
                        activationPendingResultId:
                            root.activationPendingResultId
                        status: root.applicationStatus
                        queryPending: root.applicationQueryPending
                        errorText: root.applicationErrorText
                        emptyText: qsTr("No matching applications")
                        interactive: root.applicationResultsEnabled
                        animationsEnabled: root.animationsEnabled
                        layoutDirection: root.layoutDirection
                        maxRows: 3
                        width: parent.width
                        visible: root.applicationResultsEnabled

                        onSelectionRequested: (resultId, resultKind) =>
                            root.resultSelectionRequested(resultId, resultKind)
                        onActivationRequested: (resultId, resultKind, actionId) =>
                            root.resultActivationRequested(
                                resultId,
                                resultKind,
                                actionId
                            )
                        onNavigationBoundaryRequested:
                            (sectionId, direction) =>
                                root.focusAdjacentSection(sectionId, direction)
                        onRetryRequested: sectionId =>
                            root.providerRetryRequested(sectionId)
                    }

                    SearchResultSection {
                        id: fileSection

                        resultModel: root.fileModel
                        sectionId: "files"
                        title: qsTr("Files")
                        selectedResultId: root.selectedResultKind === "file"
                            ? root.selectedResultId : ""
                        activationPendingResultId:
                            root.activationPendingResultId
                        status: root.fileStatus
                        queryPending: root.fileQueryPending
                        errorText: root.fileErrorText
                        emptyText: qsTr("No matching files")
                        interactive: root.fileResultsEnabled
                        retainedResultsAvailable: root.fileResultsEnabled
                        animationsEnabled: root.animationsEnabled
                        layoutDirection: root.layoutDirection
                        maxRows: 3
                        width: parent.width
                        visible: root.fileResultsEnabled

                        onSelectionRequested: (resultId, resultKind) =>
                            root.resultSelectionRequested(resultId, resultKind)
                        onActivationRequested: (resultId, resultKind, actionId) =>
                            root.resultActivationRequested(
                                resultId,
                                resultKind,
                                actionId
                            )
                        onNavigationBoundaryRequested:
                            (sectionId, direction) =>
                                root.focusAdjacentSection(sectionId, direction)
                        onRetryRequested: sectionId =>
                            root.providerRetryRequested(sectionId)
                    }

                    SearchResultSection {
                        id: folderSection

                        resultModel: root.folderModel
                        sectionId: "folders"
                        title: qsTr("Folders")
                        selectedResultId: root.selectedResultKind === "folder"
                            ? root.selectedResultId : ""
                        activationPendingResultId:
                            root.activationPendingResultId
                        status: root.folderStatus
                        queryPending: root.folderQueryPending
                        errorText: root.folderErrorText
                        emptyText: qsTr("No matching folders")
                        interactive: root.folderResultsEnabled
                        retainedResultsAvailable: root.folderResultsEnabled
                        animationsEnabled: root.animationsEnabled
                        layoutDirection: root.layoutDirection
                        maxRows: 3
                        width: parent.width
                        visible: root.folderResultsEnabled

                        onSelectionRequested: (resultId, resultKind) =>
                            root.resultSelectionRequested(resultId, resultKind)
                        onActivationRequested: (resultId, resultKind, actionId) =>
                            root.resultActivationRequested(
                                resultId,
                                resultKind,
                                actionId
                            )
                        onNavigationBoundaryRequested:
                            (sectionId, direction) =>
                                root.focusAdjacentSection(sectionId, direction)
                        onRetryRequested: sectionId =>
                            root.providerRetryRequested(sectionId)
                    }

                    SearchResultSection {
                        id: webSection

                        resultModel: root.webModel
                        sectionId: "web"
                        title: qsTr("Web")
                        selectedResultId: root.selectedResultKind === "web"
                            ? root.selectedResultId : ""
                        activationPendingResultId:
                            root.activationPendingResultId
                        status: root.webStatus
                        queryPending: root.webQueryPending
                        errorText: root.webErrorText
                        emptyText: qsTr("Web search is unavailable")
                        interactive: root.webResultsEnabled
                        animationsEnabled: root.animationsEnabled
                        layoutDirection: root.layoutDirection
                        maxRows: 1
                        width: parent.width
                        visible: root.webResultsEnabled

                        onSelectionRequested: (resultId, resultKind) =>
                            root.resultSelectionRequested(resultId, resultKind)
                        onActivationRequested: (resultId, resultKind, actionId) =>
                            root.resultActivationRequested(
                                resultId,
                                resultKind,
                                actionId
                            )
                        onNavigationBoundaryRequested:
                            (sectionId, direction) =>
                                root.focusAdjacentSection(sectionId, direction)
                        onRetryRequested: sectionId =>
                            root.providerRetryRequested(sectionId)
                    }
                }
            }

            Rectangle {
                id: activationAlert

                objectName: "searchBarActivationAlert"
                x: 0
                y: queryInput.height + 8
                width: parent.width
                height: visible ? 48 : 0
                visible: root.activationErrorText.length > 0
                radius: 13
                color: ShellTheme.errorContainer
                border.width: 1
                border.color: ShellTheme.errorOutline
                Accessible.role: Accessible.AlertMessage
                Accessible.name: qsTr("Search result activation failed")
                Accessible.description: root.activationErrorText

                Text {
                    font.family: ShellTheme.fontFamily
                    anchors.fill: parent
                    anchors.margins: 12
                    text: root.activationErrorText
                    color: ShellTheme.errorContainerForeground
                    font.pixelSize: 12
                    verticalAlignment: Text.AlignVCenter
                    wrapMode: Text.Wrap
                    maximumLineCount: 2
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                }
            }

            Item {
                objectName: "searchBarEmptyState"
                x: 0
                y: activationAlert.visible
                    ? activationAlert.y + activationAlert.height + 8
                    : queryInput.height + 10
                width: parent.width
                height: Math.max(0, parent.height - y)
                visible: !root.hasQuery
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Start typing to search")
                Accessible.description: qsTr(
                    "Applications, files, folders, and Web results stay in separate sections."
                )

                Column {
                    anchors.centerIn: parent
                    width: Math.min(parent.width - 32, 440)
                    spacing: 9

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 54
                        height: 54
                        radius: 18
                        color: ShellTheme.well
                        border.width: 1
                        border.color: ShellTheme.outline

                        Text {
                            font.family: ShellTheme.fontFamily
                            anchors.centerIn: parent
                            text: "⌕"
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 25
                            textFormat: Text.PlainText
                            Accessible.ignored: true
                        }
                    }

                    Text {
                        font.family: ShellTheme.fontFamily
                        width: parent.width
                        text: qsTr("Start typing to search")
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
                        text: qsTr(
                            "Local results stay grouped. Web opens only when you choose its final row."
                        )
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                }
            }
        }
    }
}
