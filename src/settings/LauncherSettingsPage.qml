pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property var favoriteDesktopIds
    required property var applicationModel
    required property string catalogStatus
    required property bool shellBorderEnabled
    required property int shellBorderWidth
    property var catalogGeneration: 0
    property string catalogErrorCode: "none"
    property string catalogFilterText: ""
    property bool queryPending: false
    property string queryErrorText: ""
    property bool refreshPending: false
    property bool configAvailable: false
    property bool operationBusy: false
    property string operationErrorText: ""
    property bool active: false
    property bool animationsEnabled: true
    property int layoutDirection: Application.layoutDirection
    property real contentTopMargin: 28
    property int maximumFavorites: 64

    property var draftFavoriteDesktopIds: []
    property var trustedFavoriteDesktopIds: []
    property var pendingExternalFavoriteDesktopIds: []
    property var applicationCache: ({})
    property bool projectionInitialized: false
    property bool externalChangeWhileEditing: false
    property bool fullCatalogObserved: false
    property string pendingOperation: ""
    property bool pendingOperationObservedBusy: false
    property string localOperationError: ""
    property string pickerMode: "add"
    property int replacementIndex: -1
    property bool sessionAnnounced: false

    readonly property bool compact: width < 760
    readonly property int renderedShellBorderWidth: shellBorderEnabled
        ? Math.max(0, Math.min(20, shellBorderWidth)) : 0
    readonly property string sharedBorderStatusText: {
        if (!shellBorderEnabled)
            return qsTr("Off · %1 px retained").arg(shellBorderWidth);
        if (renderedShellBorderWidth === 0)
            return qsTr("On · 0 px");
        return qsTr("On · %1 px · Theme color")
            .arg(renderedShellBorderWidth);
    }
    readonly property bool catalogUsable:
        catalogStatus === "ready" || catalogStatus === "degraded"
    readonly property int applicationCount: modelCount(applicationModel)
    readonly property bool draftDirty:
        projectionInitialized
        && !arraysEqual(draftFavoriteDesktopIds, trustedFavoriteDesktopIds)
    readonly property bool draftValid:
        draftFavoriteDesktopIds.length <= maximumFavorites
        && duplicateDesktopId(draftFavoriteDesktopIds).length === 0
    readonly property bool controlsEnabled:
        configAvailable && !operationBusy && !externalChangeWhileEditing
    readonly property bool saveEnabled:
        controlsEnabled && draftDirty && draftValid
        && pendingOperation.length === 0
    readonly property bool resetEnabled:
        configAvailable && !operationBusy && pendingOperation.length === 0
        && (trustedFavoriteDesktopIds.length > 0 || draftDirty)
    readonly property var favoriteRows: buildFavoriteRows()
    readonly property int missingFavoriteCount: {
        let count = 0;
        for (const row of favoriteRows) {
            if (row.missing)
                ++count;
        }
        return count;
    }
    readonly property string draftIssue: {
        if (draftFavoriteDesktopIds.length > maximumFavorites)
            return qsTr("Choose no more than %1 favorites.").arg(maximumFavorites);
        const duplicate = duplicateDesktopId(draftFavoriteDesktopIds);
        if (duplicate.length > 0)
            return qsTr("%1 appears more than once. Remove the duplicate before saving.").arg(duplicate);
        return "";
    }
    readonly property string catalogStatusTitle: {
        if (catalogStatus === "ready")
            return qsTr("Application catalog ready");
        if (catalogStatus === "degraded")
            return qsTr("Using the last available catalog");
        if (catalogStatus === "initializing")
            return qsTr("Loading applications…");
        return qsTr("Application catalog unavailable");
    }
    readonly property string catalogStatusDetail: {
        if (catalogStatus === "ready")
            return qsTr("%1 installed applications available").arg(applicationCount);
        if (catalogStatus === "degraded")
            return qsTr("The catalog may be out of date. Existing favorites remain preserved.");
        if (catalogStatus === "initializing")
            return qsTr("Launchd is building the application catalog.");
        if (catalogErrorCode === "source-unavailable")
            return qsTr("Launchd is not available. Saved desktop IDs remain visible and unchanged.");
        return qsTr("Applications cannot be browsed right now. Saved desktop IDs remain visible and unchanged.");
    }

    signal saveRequested(var favoriteDesktopIds)
    signal resetRequested()
    signal filterRequested(string filterText)
    signal catalogRefreshRequested()
    signal sessionBeginRequested()
    signal sessionEndRequested()
    signal sharedBorderSettingsRequested()

    function copyStringList(values) {
        const copy = [];
        if (!values || typeof values.length !== "number")
            return copy;
        for (let index = 0; index < values.length; ++index)
            copy.push(String(values[index]));
        return copy;
    }

    function arraysEqual(left, right) {
        if (!left || !right || left.length !== right.length)
            return false;
        for (let index = 0; index < left.length; ++index) {
            if (String(left[index]) !== String(right[index]))
                return false;
        }
        return true;
    }

    function duplicateDesktopId(values) {
        const seen = {};
        for (let index = 0; index < values.length; ++index) {
            const desktopId = String(values[index]);
            if (seen[desktopId] === true)
                return desktopId;
            seen[desktopId] = true;
        }
        return "";
    }

    function modelCount(model) {
        if (!model)
            return 0;
        if (typeof model.count === "number")
            return model.count;
        if (typeof model.length === "number")
            return model.length;
        return 0;
    }

    function applicationAt(index) {
        if (!applicationModel || index < 0 || index >= applicationCount)
            return null;
        if (typeof applicationModel.get === "function")
            return applicationModel.get(index);
        return applicationModel[index];
    }

    function indexOfDraft(desktopId) {
        for (let index = 0; index < draftFavoriteDesktopIds.length; ++index) {
            if (String(draftFavoriteDesktopIds[index]) === desktopId)
                return index;
        }
        return -1;
    }

    function cacheVisibleApplications() {
        if (!catalogUsable)
            return;
        let next = Object.assign({}, applicationCache);
        for (let index = 0; index < applicationCount; ++index) {
            const application = applicationAt(index);
            if (!application || application.desktopId === undefined)
                continue;
            const desktopId = String(application.desktopId);
            if (desktopId.length === 0)
                continue;
            next[desktopId] = {
                desktopId: desktopId,
                name: application.name === undefined
                    ? desktopId : String(application.name),
                genericName: application.genericName === undefined
                    ? "" : String(application.genericName),
                comment: application.comment === undefined
                    ? "" : String(application.comment),
                iconSource: application.iconSource === undefined
                    ? "" : String(application.iconSource)
            };
        }
        applicationCache = next;
        if (!queryPending && catalogFilterText.trim().length === 0)
            fullCatalogObserved = true;
    }

    function buildFavoriteRows() {
        applicationCache;
        fullCatalogObserved;
        const rows = [];
        for (let index = 0; index < draftFavoriteDesktopIds.length; ++index) {
            const desktopId = String(draftFavoriteDesktopIds[index]);
            const application = applicationCache[desktopId];
            rows.push({
                desktopId: desktopId,
                name: application ? application.name : desktopId,
                genericName: application ? application.genericName : "",
                comment: application ? application.comment : "",
                iconSource: application ? application.iconSource : "",
                missing: !application && fullCatalogObserved,
                checking: !application && !fullCatalogObserved
            });
        }
        return rows;
    }

    function acceptAuthority(values) {
        const copy = copyStringList(values);
        trustedFavoriteDesktopIds = copy;
        draftFavoriteDesktopIds = copyStringList(copy);
        pendingExternalFavoriteDesktopIds = [];
        externalChangeWhileEditing = false;
        projectionInitialized = true;
        pickerMode = "add";
        replacementIndex = -1;
    }

    function synchronizeAuthority() {
        const incoming = copyStringList(favoriteDesktopIds);
        if (!projectionInitialized) {
            acceptAuthority(incoming);
            return;
        }
        if (arraysEqual(incoming, trustedFavoriteDesktopIds))
            return;
        if (pendingOperation === "reset") {
            acceptAuthority(incoming);
            pendingOperation = "";
            pendingOperationObservedBusy = false;
            localOperationError = "";
            return;
        }
        if (pendingOperation === "save"
                && arraysEqual(incoming, draftFavoriteDesktopIds)) {
            acceptAuthority(incoming);
            pendingOperation = "";
            pendingOperationObservedBusy = false;
            localOperationError = "";
            return;
        }
        if (draftDirty || externalChangeWhileEditing) {
            pendingExternalFavoriteDesktopIds = incoming;
            externalChangeWhileEditing = true;
            return;
        }
        acceptAuthority(incoming);
    }

    function loadExternalFavorites() {
        if (!externalChangeWhileEditing)
            return;
        acceptAuthority(pendingExternalFavoriteDesktopIds);
        localOperationError = "";
    }

    function keepDraftAgainstExternal() {
        if (!externalChangeWhileEditing)
            return;
        trustedFavoriteDesktopIds = copyStringList(
            pendingExternalFavoriteDesktopIds
        );
        pendingExternalFavoriteDesktopIds = [];
        externalChangeWhileEditing = false;
        localOperationError = "";
    }

    function moveFavorite(fromIndex, toIndex) {
        if (!controlsEnabled || fromIndex < 0 || toIndex < 0
                || fromIndex >= draftFavoriteDesktopIds.length
                || toIndex >= draftFavoriteDesktopIds.length
                || fromIndex === toIndex) {
            return;
        }
        const next = copyStringList(draftFavoriteDesktopIds);
        const desktopId = next.splice(fromIndex, 1)[0];
        next.splice(toIndex, 0, desktopId);
        draftFavoriteDesktopIds = next;
        localOperationError = "";
    }

    function removeFavorite(index) {
        if (!controlsEnabled || index < 0
                || index >= draftFavoriteDesktopIds.length) {
            return;
        }
        const next = copyStringList(draftFavoriteDesktopIds);
        next.splice(index, 1);
        draftFavoriteDesktopIds = next;
        if (pickerMode === "replace") {
            if (replacementIndex === index) {
                cancelRepair();
            } else if (replacementIndex > index) {
                --replacementIndex;
            }
        }
        localOperationError = "";
    }

    function beginRepair(index) {
        if (!controlsEnabled || index < 0
                || index >= draftFavoriteDesktopIds.length) {
            return;
        }
        pickerMode = "replace";
        replacementIndex = index;
        pickerSearch.forceActiveFocus();
    }

    function cancelRepair() {
        pickerMode = "add";
        replacementIndex = -1;
    }

    function chooseApplication(desktopId) {
        if (!controlsEnabled || desktopId.length === 0)
            return;
        const existingIndex = indexOfDraft(desktopId);
        if (existingIndex >= 0 && (pickerMode !== "replace"
                || existingIndex !== replacementIndex)) {
            localOperationError = qsTr("That application is already a favorite.");
            return;
        }
        const next = copyStringList(draftFavoriteDesktopIds);
        if (pickerMode === "replace") {
            if (replacementIndex < 0 || replacementIndex >= next.length)
                return;
            next[replacementIndex] = desktopId;
            draftFavoriteDesktopIds = next;
            cancelRepair();
        } else {
            if (next.length >= maximumFavorites) {
                localOperationError = qsTr("The %1-favorite limit has been reached.").arg(maximumFavorites);
                return;
            }
            next.push(desktopId);
            draftFavoriteDesktopIds = next;
        }
        localOperationError = "";
    }

    function submitSave() {
        if (!saveEnabled)
            return;
        pendingOperation = "save";
        pendingOperationObservedBusy = false;
        localOperationError = "";
        saveRequested(copyStringList(draftFavoriteDesktopIds));
    }

    function submitReset() {
        if (!resetEnabled)
            return;
        pendingOperation = "reset";
        pendingOperationObservedBusy = false;
        localOperationError = "";
        resetRequested();
    }

    function updateSessionAnnouncement() {
        if (active && !sessionAnnounced) {
            sessionAnnounced = true;
            sessionBeginRequested();
        } else if (!active && sessionAnnounced) {
            sessionAnnounced = false;
            sessionEndRequested();
        }
    }

    onFavoriteDesktopIdsChanged: synchronizeAuthority()
    onApplicationCountChanged: Qt.callLater(cacheVisibleApplications)
    onCatalogStatusChanged: Qt.callLater(cacheVisibleApplications)
    onCatalogFilterTextChanged: {
        if (!pickerSearch.activeFocus
                && pickerSearch.text !== catalogFilterText) {
            pickerSearch.text = catalogFilterText;
        }
        Qt.callLater(cacheVisibleApplications);
    }
    onQueryPendingChanged: Qt.callLater(cacheVisibleApplications)
    onCatalogGenerationChanged: {
        applicationCache = {};
        fullCatalogObserved = false;
        Qt.callLater(cacheVisibleApplications);
    }
    onOperationBusyChanged: {
        if (pendingOperation.length === 0)
            return;
        if (operationBusy) {
            pendingOperationObservedBusy = true;
        } else if (pendingOperationObservedBusy) {
            operationSettlement.restart();
        }
    }
    onOperationErrorTextChanged: {
        if (pendingOperation.length > 0 && operationErrorText.length > 0) {
            localOperationError = operationErrorText;
            pendingOperation = "";
            pendingOperationObservedBusy = false;
        }
    }
    onActiveChanged: updateSessionAnnouncement()

    Component.onCompleted: {
        synchronizeAuthority();
        pickerSearch.text = catalogFilterText;
        Qt.callLater(cacheVisibleApplications);
        updateSessionAnnouncement();
    }
    Component.onDestruction: {
        if (sessionAnnounced)
            sessionEndRequested();
    }

    Timer {
        id: operationSettlement

        interval: 350
        onTriggered: {
            if (root.pendingOperation.length === 0)
                return;
            if (root.operationErrorText.length > 0) {
                root.localOperationError = root.operationErrorText;
            } else if (root.pendingOperation === "save"
                    && root.arraysEqual(root.favoriteDesktopIds,
                        root.draftFavoriteDesktopIds)) {
                root.acceptAuthority(root.favoriteDesktopIds);
            } else if (root.pendingOperation === "reset") {
                root.acceptAuthority(root.favoriteDesktopIds);
            } else {
                root.localOperationError = qsTr("The settings service finished without publishing the updated favorites. Try again.");
            }
            root.pendingOperation = "";
            root.pendingOperationObservedBusy = false;
        }
    }

    background: Rectangle {
        color: ShellTheme.canvas
    }

    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    ScrollView {
        id: pageScroll

        anchors.fill: parent
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: Math.max(24, (pageScroll.availableWidth - width) / 2)
            width: Math.max(0, Math.min(pageScroll.availableWidth - 48, 980))
            spacing: root.compact ? 14 : 20

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: root.compact
                    ? Math.min(root.contentTopMargin, 12)
                    : root.contentTopMargin
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 16

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Label {
                        text: qsTr("Launcher")
                        color: ShellTheme.onSurface
                        font.pixelSize: 30
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Choose the applications that stay one step away in Launchd.")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                    }
                }

                Rectangle {
                    Layout.preferredWidth: catalogPillLabel.implicitWidth + 34
                    Layout.preferredHeight: 34
                    radius: 17
                    color: root.catalogUsable
                        ? ShellTheme.successContainer
                        : root.catalogStatus === "initializing"
                            ? ShellTheme.infoContainer
                            : ShellTheme.warningContainer
                    border.width: 1
                    border.color: root.catalogUsable
                        ? ShellTheme.successOutline
                        : root.catalogStatus === "initializing"
                            ? ShellTheme.infoOutline
                            : ShellTheme.warningOutline

                    RowLayout {
                        anchors.centerIn: parent
                        spacing: 7

                        Rectangle {
                            Layout.preferredWidth: 7
                            Layout.preferredHeight: 7
                            radius: 4
                            color: root.catalogUsable
                                ? ShellTheme.success
                                : root.catalogStatus === "initializing"
                                    ? ShellTheme.info : ShellTheme.warning
                        }

                        Label {
                            id: catalogPillLabel

                            text: root.catalogStatus === "ready"
                                ? qsTr("Catalog ready")
                                : root.catalogStatus === "degraded"
                                    ? qsTr("Catalog cached")
                                    : root.catalogStatus === "initializing"
                                        ? qsTr("Loading") : qsTr("Offline")
                            color: root.catalogUsable
                                ? ShellTheme.successContainerForeground
                                : root.catalogStatus === "initializing"
                                    ? ShellTheme.infoContainerForeground
                                    : ShellTheme.warningContainerForeground
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                        }
                    }
                }
            }

            Frame {
                id: launcherPreview

                objectName: "launcherSettingsPreview"
                Layout.fillWidth: true
                Layout.preferredHeight: root.compact ? 170 : 196
                padding: root.compact ? 16 : 22

                background: Rectangle {
                    radius: 22
                    color: ShellTheme.well
                    border.width: 1
                    border.color: ShellTheme.outline

                    Rectangle {
                        anchors {
                            right: parent.right
                            top: parent.top
                            margins: 18
                        }
                        width: 104
                        height: 104
                        radius: 52
                        color: Qt.rgba(
                            ShellTheme.primary.r,
                            ShellTheme.primary.g,
                            ShellTheme.primary.b,
                            0.08
                        )
                    }
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: root.compact ? 12 : 22

                    Item {
                        Layout.preferredWidth: root.compact ? 82 : 130
                        Layout.fillHeight: true

                        Rectangle {
                            anchors.centerIn: parent
                            width: root.compact ? 72 : 104
                            height: width
                            radius: root.compact ? 22 : 30
                            color: ShellTheme.primaryContainer
                            border.width: 1
                            border.color: ShellTheme.primary

                            Grid {
                                anchors.centerIn: parent
                                columns: 3
                                spacing: root.compact ? 5 : 7

                                Repeater {
                                    model: 9

                                    Rectangle {
                                        required property int index
                                        width: root.compact ? 10 : 14
                                        height: width
                                        radius: 4
                                        color: index < Math.min(
                                            root.favoriteRows.length, 9
                                        ) ? ShellTheme.primaryContainerForeground
                                            : Qt.rgba(
                                                ShellTheme.primaryContainerForeground.r,
                                                ShellTheme.primaryContainerForeground.g,
                                                ShellTheme.primaryContainerForeground.b,
                                                0.30
                                            )
                                    }
                                }
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        spacing: 8

                        Label {
                            Layout.fillWidth: true
                            text: root.favoriteRows.length === 0
                                ? qsTr("Your fast lane is ready")
                                : qsTr("%1 favorite%2 in order")
                                    .arg(root.favoriteRows.length)
                                    .arg(root.favoriteRows.length === 1 ? "" : "s")
                            color: ShellTheme.onSurface
                            font.pixelSize: root.compact ? 17 : 20
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.favoriteRows.length === 0
                                ? qsTr("Add apps below. Launchd keeps this exact order in its Favorites view.")
                                : root.missingFavoriteCount > 0
                                    ? qsTr("Installed apps stay launchable; missing desktop IDs stay preserved for repair.")
                                    : qsTr("Launchd keeps this exact order in its Favorites view.")
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 7

                            Repeater {
                                model: Math.min(5, root.favoriteRows.length)

                                Rectangle {
                                    id: previewFavorite

                                    required property int index
                                    readonly property var row:
                                        root.favoriteRows[index]
                                    Layout.preferredWidth: root.compact ? 35 : 42
                                    Layout.preferredHeight: width
                                    radius: 12
                                    color: row.missing
                                        ? ShellTheme.warningContainer
                                        : ShellTheme.card
                                    border.width: 1
                                    border.color: row.missing
                                        ? ShellTheme.warningOutline
                                        : ShellTheme.outline

                                    Image {
                                        anchors.fill: parent
                                        anchors.margins: 7
                                        source: previewFavorite.row.iconSource
                                        sourceSize.width: 30
                                        sourceSize.height: 30
                                        fillMode: Image.PreserveAspectFit
                                        asynchronous: true
                                        visible: status === Image.Ready
                                        Accessible.ignored: true
                                    }

                                    Label {
                                        anchors.centerIn: parent
                                        visible: parent.children[0].status
                                            !== Image.Ready
                                        text: previewFavorite.row.missing
                                            ? "!" : previewFavorite.row.name
                                                .trim().charAt(0).toUpperCase()
                                        color: previewFavorite.row.missing
                                            ? ShellTheme.warningContainerForeground
                                            : ShellTheme.onSurface
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                        Accessible.ignored: true
                                    }
                                }
                            }

                            Label {
                                visible: root.favoriteRows.length > 5
                                text: qsTr("+%1").arg(
                                    root.favoriteRows.length - 5
                                )
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 13
                                font.weight: Font.DemiBold
                            }

                            Item { Layout.fillWidth: true }
                        }
                    }
                }
            }

            Frame {
                objectName: "launcherSharedBorderCard"
                Layout.fillWidth: true
                padding: root.compact ? 16 : 20

                background: Rectangle {
                    radius: 18
                    color: ShellTheme.card
                    border.width: 1
                    border.color: ShellTheme.outline
                }

                GridLayout {
                    anchors.fill: parent
                    columns: root.compact ? 1 : 3
                    columnSpacing: 18
                    rowSpacing: 14

                    Item {
                        Layout.preferredWidth: 54
                        Layout.preferredHeight: 54
                        Layout.alignment: root.compact
                            ? Qt.AlignLeft : Qt.AlignVCenter

                        Rectangle {
                            anchors.fill: parent
                            radius: 16
                            color: ShellTheme.floating
                            border.width: 1
                            border.color: ShellTheme.outline

                            Rectangle {
                                objectName: "launcherSharedBorderSwatch"
                                anchors.centerIn: parent
                                width: 28
                                height: 28
                                radius: 9
                                color: ShellTheme.shellBorder
                                opacity: root.renderedShellBorderWidth > 0
                                    ? 1 : 0.48

                                Accessible.role: Accessible.Indicator
                                Accessible.name: qsTr("Shared shell border theme color")
                                Accessible.description:
                                    root.sharedBorderStatusText
                            }
                        }
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        spacing: 4

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Shared shell border")
                            color: ShellTheme.onSurface
                            font.pixelSize: 18
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }

                        Label {
                            objectName: "launcherSharedBorderStatus"
                            Layout.fillWidth: true
                            text: root.sharedBorderStatusText
                            color: ShellTheme.primary
                            font.pixelSize: 12
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }

                        Label {
                            objectName: "launcherSharedBorderDescription"
                            Layout.fillWidth: true
                            text: qsTr("Launchd follows the shared border visibility, width, and theme color used by the Bar. Its content padding stays unchanged as the border grows.")
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }

                    Button {
                        objectName: "openSharedBorderSettingsButton"
                        Layout.fillWidth: root.compact
                        Layout.alignment: root.compact
                            ? Qt.AlignLeft : Qt.AlignVCenter
                        implicitHeight: Math.max(
                            44,
                            implicitBackgroundHeight,
                            implicitContentHeight + topPadding + bottomPadding
                        )
                        text: qsTr("Open border settings")
                        Accessible.name: qsTr("Open shared shell border settings")
                        Accessible.description: qsTr("Go to the existing shared border controls on the Bar page")

                        onClicked: root.sharedBorderSettingsRequested()
                    }
                }
            }

            Frame {
                objectName: "launcherConfigUnavailableBanner"
                Layout.fillWidth: true
                visible: !root.configAvailable
                padding: 16

                background: Rectangle {
                    radius: 14
                    color: ShellTheme.warningContainer
                    border.width: 1
                    border.color: ShellTheme.warningOutline
                }

                Label {
                    anchors.fill: parent
                    text: qsTr("Launcher favorites are read-only while the Settings service is unavailable. Your saved desktop IDs remain preserved.")
                    color: ShellTheme.warningContainerForeground
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            Frame {
                id: conflictBanner

                objectName: "launcherExternalChangeBanner"
                Layout.fillWidth: true
                visible: root.externalChangeWhileEditing
                padding: 16

                background: Rectangle {
                    radius: 14
                    color: ShellTheme.errorContainer
                    border.width: 1
                    border.color: ShellTheme.errorOutline
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Favorites changed somewhere else")
                            color: ShellTheme.errorContainerForeground
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Your draft is preserved. Load the newer list, or keep this draft and save it over the newer list after review.")
                            color: ShellTheme.errorContainerForeground
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                    }

                    Button {
                        objectName: "keepLauncherDraftButton"
                        text: qsTr("Keep draft")
                        onClicked: root.keepDraftAgainstExternal()
                    }

                    Button {
                        objectName: "loadLauncherExternalButton"
                        text: qsTr("Load newer")
                        onClicked: root.loadExternalFavorites()
                    }
                }
            }

            Frame {
                objectName: "launcherOperationErrorBanner"
                Layout.fillWidth: true
                visible: root.localOperationError.length > 0
                    || root.draftIssue.length > 0
                padding: 16

                background: Rectangle {
                    radius: 14
                    color: ShellTheme.errorContainer
                    border.width: 1
                    border.color: ShellTheme.errorOutline
                }

                Label {
                    anchors.fill: parent
                    text: root.draftIssue.length > 0
                        ? root.draftIssue
                        : qsTr("Launcher favorites could not be saved. %1")
                            .arg(root.localOperationError)
                    color: ShellTheme.errorContainerForeground
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            GridLayout {
                Layout.fillWidth: true
                columns: root.compact ? 1 : 2
                columnSpacing: 18
                rowSpacing: 18

                Frame {
                    id: favoritesCard

                    objectName: "launcherFavoritesCard"
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    padding: 20

                    background: Rectangle {
                        radius: 18
                        color: ShellTheme.card
                        border.width: 1
                        border.color: ShellTheme.outline
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 14

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Favorite order")
                                    color: ShellTheme.onSurface
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                    Accessible.role: Accessible.Heading
                                    Accessible.name: text
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Move, repair, or remove entries. Changes wait for Save.")
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }
                            }

                            Label {
                                text: qsTr("%1 / %2")
                                    .arg(root.favoriteRows.length)
                                    .arg(root.maximumFavorites)
                                color: root.favoriteRows.length
                                    >= root.maximumFavorites
                                    ? ShellTheme.warning
                                    : ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                            }
                        }

                        ColumnLayout {
                            id: favoriteList

                            objectName: "launcherFavoriteList"
                            Layout.fillWidth: true
                            spacing: 8

                            Repeater {
                                model: root.favoriteRows

                                delegate: Frame {
                                    id: favoriteRow

                                    required property int index
                                    required property var modelData
                                    objectName: "launcherFavoriteRow-"
                                        + modelData.desktopId
                                    Layout.fillWidth: true
                                    padding: 10

                                    background: Rectangle {
                                        radius: 13
                                        color: favoriteRow.modelData.missing
                                            ? ShellTheme.warningContainer
                                            : ShellTheme.well
                                        border.width: 1
                                        border.color:
                                            favoriteRow.modelData.missing
                                                ? ShellTheme.warningOutline
                                                : ShellTheme.outline
                                    }

                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 9

                                        Label {
                                            Layout.preferredWidth: 22
                                            text: String(favoriteRow.index + 1)
                                            color: favoriteRow.modelData.missing
                                                ? ShellTheme.warningContainerForeground
                                                : ShellTheme.primary
                                            font.pixelSize: 12
                                            font.weight: Font.DemiBold
                                            horizontalAlignment: Text.AlignHCenter
                                        }

                                        Rectangle {
                                            Layout.preferredWidth: 38
                                            Layout.preferredHeight: 38
                                            radius: 11
                                            color: favoriteRow.modelData.missing
                                                ? Qt.rgba(0, 0, 0, 0.08)
                                                : ShellTheme.card
                                            border.width: 1
                                            border.color:
                                                favoriteRow.modelData.missing
                                                    ? ShellTheme.warningOutline
                                                    : ShellTheme.outline

                                            Image {
                                                anchors.fill: parent
                                                anchors.margins: 6
                                                source: favoriteRow.modelData.iconSource
                                                sourceSize.width: 26
                                                sourceSize.height: 26
                                                fillMode: Image.PreserveAspectFit
                                                asynchronous: true
                                                visible: status === Image.Ready
                                                Accessible.ignored: true
                                            }

                                            Label {
                                                anchors.centerIn: parent
                                                visible: parent.children[0].status
                                                    !== Image.Ready
                                                text: favoriteRow.modelData.missing
                                                    ? "!"
                                                    : favoriteRow.modelData.name
                                                        .trim().charAt(0)
                                                        .toUpperCase()
                                                color: favoriteRow.modelData.missing
                                                    ? ShellTheme.warningContainerForeground
                                                    : ShellTheme.onSurface
                                                font.weight: Font.DemiBold
                                                Accessible.ignored: true
                                            }
                                        }

                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            Layout.minimumWidth: 0
                                            spacing: 2

                                            Label {
                                                Layout.fillWidth: true
                                                text: favoriteRow.modelData.name
                                                color: favoriteRow.modelData.missing
                                                    ? ShellTheme.warningContainerForeground
                                                    : ShellTheme.onSurface
                                                font.pixelSize: 13
                                                font.weight: Font.DemiBold
                                                elide: Text.ElideMiddle
                                                textFormat: Text.PlainText
                                            }

                                            Label {
                                                Layout.fillWidth: true
                                                text: favoriteRow.modelData.missing
                                                    ? qsTr("Missing application · desktop ID preserved")
                                                    : favoriteRow.modelData.checking
                                                        ? qsTr("Checking the application catalog…")
                                                        : favoriteRow.modelData.genericName.length > 0
                                                            ? favoriteRow.modelData.genericName
                                                            : favoriteRow.modelData.desktopId
                                                color: favoriteRow.modelData.missing
                                                    ? ShellTheme.warningContainerForeground
                                                    : ShellTheme.onSurfaceMuted
                                                font.pixelSize: 11
                                                elide: Text.ElideRight
                                                textFormat: Text.PlainText
                                            }
                                        }

                                        Button {
                                            objectName: "moveLauncherFavoriteUp-"
                                                + favoriteRow.index
                                            text: "↑"
                                            implicitWidth: 40
                                            implicitHeight: 40
                                            enabled: root.controlsEnabled
                                                && favoriteRow.index > 0
                                            Accessible.name: qsTr("Move %1 earlier")
                                                .arg(favoriteRow.modelData.name)
                                            onClicked: root.moveFavorite(
                                                favoriteRow.index,
                                                favoriteRow.index - 1
                                            )
                                        }

                                        Button {
                                            objectName: "moveLauncherFavoriteDown-"
                                                + favoriteRow.index
                                            text: "↓"
                                            implicitWidth: 40
                                            implicitHeight: 40
                                            enabled: root.controlsEnabled
                                                && favoriteRow.index
                                                    < root.favoriteRows.length - 1
                                            Accessible.name: qsTr("Move %1 later")
                                                .arg(favoriteRow.modelData.name)
                                            onClicked: root.moveFavorite(
                                                favoriteRow.index,
                                                favoriteRow.index + 1
                                            )
                                        }

                                        Button {
                                            objectName: "repairLauncherFavorite-"
                                                + favoriteRow.index
                                            visible: favoriteRow.modelData.missing
                                            text: qsTr("Repair")
                                            enabled: root.controlsEnabled
                                            Accessible.name: qsTr("Replace missing favorite %1")
                                                .arg(favoriteRow.modelData.desktopId)
                                            onClicked: root.beginRepair(
                                                favoriteRow.index
                                            )
                                        }

                                        Button {
                                            objectName: "removeLauncherFavorite-"
                                                + favoriteRow.index
                                            text: "×"
                                            implicitWidth: 40
                                            implicitHeight: 40
                                            enabled: root.controlsEnabled
                                            Accessible.name: qsTr("Remove %1 from favorites")
                                                .arg(favoriteRow.modelData.name)
                                            onClicked: root.removeFavorite(
                                                favoriteRow.index
                                            )
                                        }
                                    }
                                }
                            }

                            Frame {
                                objectName: "launcherFavoritesEmptyState"
                                Layout.fillWidth: true
                                visible: root.favoriteRows.length === 0
                                padding: 20

                                background: Rectangle {
                                    radius: 14
                                    color: ShellTheme.well
                                    border.width: 1
                                    border.color: ShellTheme.outline
                                }

                                ColumnLayout {
                                    anchors.fill: parent
                                    spacing: 5

                                    Label {
                                        Layout.alignment: Qt.AlignHCenter
                                        text: "☆"
                                        color: ShellTheme.primary
                                        font.pixelSize: 28
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("No favorites yet")
                                        color: ShellTheme.onSurface
                                        font.weight: Font.DemiBold
                                        horizontalAlignment: Text.AlignHCenter
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Choose an installed application from the catalog.")
                                        color: ShellTheme.onSurfaceMuted
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                        horizontalAlignment: Text.AlignHCenter
                                    }
                                }
                            }
                        }
                    }
                }

                Frame {
                    id: pickerCard

                    objectName: "launcherApplicationPickerCard"
                    Layout.fillWidth: true
                    Layout.alignment: Qt.AlignTop
                    padding: 20

                    background: Rectangle {
                        radius: 18
                        color: ShellTheme.card
                        border.width: 1
                        border.color: ShellTheme.outline
                    }

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 12

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 10

                            ColumnLayout {
                                Layout.fillWidth: true
                                spacing: 3

                                Label {
                                    Layout.fillWidth: true
                                    text: root.pickerMode === "replace"
                                        ? qsTr("Choose a replacement")
                                        : qsTr("Add applications")
                                    color: ShellTheme.onSurface
                                    font.pixelSize: 18
                                    font.weight: Font.DemiBold
                                    Accessible.role: Accessible.Heading
                                    Accessible.name: text
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: root.pickerMode === "replace"
                                        ? qsTr("The new app keeps this favorite's position.")
                                        : qsTr("Search the native Launchd catalog.")
                                    color: ShellTheme.onSurfaceMuted
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }
                            }

                            Button {
                                objectName: "cancelLauncherRepairButton"
                                visible: root.pickerMode === "replace"
                                text: qsTr("Cancel")
                                onClicked: root.cancelRepair()
                            }
                        }

                        TextField {
                            id: pickerSearch

                            objectName: "launcherApplicationFilter"
                            Layout.fillWidth: true
                            placeholderText: qsTr("Filter installed applications")
                            enabled: root.active && root.catalogUsable
                            selectByMouse: true
                            leftPadding: 42
                            Accessible.name: qsTr("Filter installed applications")
                            onTextEdited: root.filterRequested(text)

                            Label {
                                anchors {
                                    left: parent.left
                                    leftMargin: 15
                                    verticalCenter: parent.verticalCenter
                                }
                                text: "⌕"
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 20
                                Accessible.ignored: true
                            }
                        }

                        Frame {
                            objectName: "launcherCatalogStatus"
                            Layout.fillWidth: true
                            padding: 12

                            background: Rectangle {
                                radius: 12
                                color: root.catalogUsable
                                    ? ShellTheme.well
                                    : root.catalogStatus === "initializing"
                                        ? ShellTheme.infoContainer
                                        : ShellTheme.warningContainer
                                border.width: 1
                                border.color: root.catalogUsable
                                    ? ShellTheme.outline
                                    : root.catalogStatus === "initializing"
                                        ? ShellTheme.infoOutline
                                        : ShellTheme.warningOutline
                            }

                            RowLayout {
                                anchors.fill: parent
                                spacing: 9

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: root.catalogStatusTitle
                                        color: root.catalogUsable
                                            ? ShellTheme.onSurface
                                            : root.catalogStatus === "initializing"
                                                ? ShellTheme.infoContainerForeground
                                                : ShellTheme.warningContainerForeground
                                        font.pixelSize: 12
                                        font.weight: Font.DemiBold
                                        wrapMode: Text.Wrap
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: root.catalogStatusDetail
                                        color: root.catalogUsable
                                            ? ShellTheme.onSurfaceMuted
                                            : root.catalogStatus === "initializing"
                                                ? ShellTheme.infoContainerForeground
                                                : ShellTheme.warningContainerForeground
                                        font.pixelSize: 11
                                        wrapMode: Text.Wrap
                                        textFormat: Text.PlainText
                                    }
                                }

                                BusyIndicator {
                                    visible: root.catalogStatus === "initializing"
                                        || root.queryPending
                                        || root.refreshPending
                                    running: visible
                                }

                                Button {
                                    objectName: "refreshLauncherCatalogButton"
                                    visible: root.catalogStatus === "degraded"
                                        || root.catalogStatus === "unavailable"
                                    text: root.refreshPending
                                        ? qsTr("Refreshing…") : qsTr("Retry")
                                    enabled: root.active && !root.refreshPending
                                    onClicked: root.catalogRefreshRequested()
                                }
                            }
                        }

                        Label {
                            objectName: "launcherQueryError"
                            Layout.fillWidth: true
                            visible: root.queryErrorText.length > 0
                            text: root.queryErrorText
                            color: ShellTheme.error
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            Accessible.role: Accessible.AlertMessage
                            Accessible.name: text
                        }

                        ListView {
                            id: applicationList

                            objectName: "launcherApplicationList"
                            Layout.fillWidth: true
                            Layout.preferredHeight: root.compact ? 330 : 430
                            clip: true
                            spacing: 7
                            model: root.applicationModel
                            boundsBehavior: Flickable.StopAtBounds
                            ScrollBar.vertical: ScrollBar {}

                            delegate: ItemDelegate {
                                id: applicationRow

                                required property int index
                                required property string desktopId
                                required property string name
                                required property string genericName
                                required property string comment
                                required property url iconSource
                                readonly property bool alreadyFavorite:
                                    root.indexOfDraft(desktopId) >= 0
                                    && (root.pickerMode !== "replace"
                                        || root.indexOfDraft(desktopId)
                                            !== root.replacementIndex)
                                readonly property bool canChoose:
                                    root.controlsEnabled
                                    && !alreadyFavorite
                                    && (root.pickerMode === "replace"
                                        || root.draftFavoriteDesktopIds.length
                                            < root.maximumFavorites)
                                objectName: "launcherApplicationChoice-"
                                    + desktopId
                                width: applicationList.width
                                    - applicationList.rightMargin
                                implicitHeight: 66
                                enabled: canChoose
                                hoverEnabled: true
                                leftPadding: 10
                                rightPadding: 10
                                Accessible.name: root.pickerMode === "replace"
                                    ? qsTr("Replace with %1").arg(name)
                                    : qsTr("Add %1 to favorites").arg(name)
                                Accessible.description: alreadyFavorite
                                    ? qsTr("Already a favorite")
                                    : genericName.length > 0
                                        ? genericName : comment
                                onClicked: root.chooseApplication(desktopId)

                                background: Rectangle {
                                    radius: 13
                                    color: applicationRow.down
                                        ? ShellTheme.surfacePressed
                                        : applicationRow.hovered
                                            ? ShellTheme.surfaceHover
                                            : ShellTheme.well
                                    border.width: applicationRow.activeFocus
                                        ? 2 : 1
                                    border.color: applicationRow.activeFocus
                                        ? ShellTheme.primary
                                        : ShellTheme.outline
                                }

                                contentItem: RowLayout {
                                    spacing: 10

                                    Rectangle {
                                        Layout.preferredWidth: 42
                                        Layout.preferredHeight: 42
                                        radius: 12
                                        color: ShellTheme.card
                                        border.width: 1
                                        border.color: ShellTheme.outline

                                        Image {
                                            anchors.fill: parent
                                            anchors.margins: 7
                                            source: applicationRow.iconSource
                                            sourceSize.width: 28
                                            sourceSize.height: 28
                                            fillMode: Image.PreserveAspectFit
                                            asynchronous: true
                                            visible: status === Image.Ready
                                            Accessible.ignored: true
                                        }

                                        Label {
                                            anchors.centerIn: parent
                                            visible: parent.children[0].status
                                                !== Image.Ready
                                            text: applicationRow.name.trim()
                                                .charAt(0).toUpperCase()
                                            color: ShellTheme.onSurface
                                            font.pixelSize: 16
                                            font.weight: Font.DemiBold
                                            Accessible.ignored: true
                                        }
                                    }

                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        spacing: 2

                                        Label {
                                            Layout.fillWidth: true
                                            text: applicationRow.name
                                            color: applicationRow.enabled
                                                ? ShellTheme.onSurface
                                                : ShellTheme.onSurfaceDisabled
                                            font.pixelSize: 13
                                            font.weight: Font.DemiBold
                                            elide: Text.ElideRight
                                            textFormat: Text.PlainText
                                        }

                                        Label {
                                            Layout.fillWidth: true
                                            text: applicationRow.genericName.length > 0
                                                ? applicationRow.genericName
                                                : applicationRow.comment
                                            color: applicationRow.enabled
                                                ? ShellTheme.onSurfaceMuted
                                                : ShellTheme.onSurfaceDisabled
                                            font.pixelSize: 11
                                            elide: Text.ElideRight
                                            textFormat: Text.PlainText
                                        }
                                    }

                                    Label {
                                        text: applicationRow.alreadyFavorite
                                            ? qsTr("Added")
                                            : root.pickerMode === "replace"
                                                ? qsTr("Replace") : "+"
                                        color: applicationRow.enabled
                                            ? ShellTheme.primary
                                            : ShellTheme.onSurfaceDisabled
                                        font.pixelSize: applicationRow.alreadyFavorite
                                            ? 11 : 18
                                        font.weight: Font.DemiBold
                                    }
                                }
                            }

                            Label {
                                anchors.centerIn: parent
                                width: Math.max(0, parent.width - 40)
                                visible: root.catalogUsable
                                    && !root.queryPending
                                    && root.applicationCount === 0
                                text: root.catalogFilterText.length > 0
                                    ? qsTr("No installed applications match this filter.")
                                    : qsTr("No launchable applications were found.")
                                color: ShellTheme.onSurfaceMuted
                                wrapMode: Text.Wrap
                                horizontalAlignment: Text.AlignHCenter
                            }
                        }
                    }
                }
            }

            Frame {
                objectName: "launcherSaveBar"
                Layout.fillWidth: true
                padding: 16

                background: Rectangle {
                    radius: 17
                    color: ShellTheme.floating
                    border.width: 1
                    border.color: root.draftDirty
                        ? ShellTheme.primary : ShellTheme.outline
                }

                RowLayout {
                    anchors.fill: parent
                    spacing: 12

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Label {
                            Layout.fillWidth: true
                            text: root.externalChangeWhileEditing
                                ? qsTr("Review the newer favorites before saving")
                                : root.pendingOperation.length > 0
                                    ? qsTr("Saving launcher favorites…")
                                    : root.draftDirty
                                        ? qsTr("Favorite order has unsaved changes")
                                        : qsTr("Favorite order is saved")
                            color: ShellTheme.onSurface
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.missingFavoriteCount > 0
                                ? qsTr("%1 missing desktop ID%2 preserved")
                                    .arg(root.missingFavoriteCount)
                                    .arg(root.missingFavoriteCount === 1
                                        ? "" : "s")
                                : qsTr("Desktop IDs are stored in this exact order.")
                            color: ShellTheme.onSurfaceMuted
                            font.pixelSize: 11
                            wrapMode: Text.Wrap
                        }
                    }

                    Button {
                        objectName: "resetLauncherFavoritesButton"
                        text: qsTr("Restore defaults")
                        enabled: root.resetEnabled
                        Accessible.description: qsTr("Restore the default empty favorites list immediately")
                        onClicked: root.submitReset()
                    }

                    Button {
                        id: saveButton

                        objectName: "saveLauncherFavoritesButton"
                        text: root.pendingOperation === "save"
                            ? qsTr("Saving…") : qsTr("Save favorites")
                        enabled: root.saveEnabled
                        Accessible.description: qsTr("Save this exact favorite order")
                        onClicked: root.submitSave()

                        background: Rectangle {
                            radius: 11
                            color: saveButton.enabled
                                ? saveButton.down
                                    ? ShellTheme.primaryContainer
                                    : ShellTheme.primary
                                : ShellTheme.neutralButton
                            border.width: saveButton.activeFocus ? 2 : 0
                            border.color: ShellTheme.primary
                        }

                        contentItem: Label {
                            text: saveButton.text
                            color: saveButton.enabled
                                ? ShellTheme.primaryForeground
                                : ShellTheme.onSurfaceDisabled
                            font.weight: Font.DemiBold
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                        }
                    }
                }
            }

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: 24
            }
        }
    }
}
