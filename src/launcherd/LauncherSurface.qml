pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import Quickshell
import Quickshell.Hyprland
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI

// Surfaced is the sole owner of this layer-shell surface and its keyboard
// focus. The full-output window has an input mask around the visible panel so
// transparent space remains click-through.
PanelWindow { // qmllint disable uncreatable-type
    id: root

    property var modelData
    required property bool presented
    required property string surfaceMode

    readonly property string outputName: root.modelData
        ? root.modelData.name : ""
    readonly property bool searchBarMode: root.surfaceMode === "search-bar"
    readonly property Item activePanel: root.searchBarMode
        ? searchBarPanel : launcherPanel
    readonly property bool windowActive: root.contentItem.Window.active
    property bool hadKeyboardFocus: false
    readonly property int panelHorizontalMargin: root.width < 420 ? 8 : 24
    readonly property int panelVerticalMargin: root.height < 500 ? 8 : 32

    signal dismissRequested(string reason)

    function focusActivePanel() {
        if (root.searchBarMode)
            searchBarPanel.focusQuery();
        else
            launcherPanel.focusFilter();
    }

    function requestFullFilter(text) {
        SearchdController.requestFullQuery(text);
        if (SearchdController.selectedFullSourceId === "applications")
            LauncherController.requestFilter(text);
    }

    function selectFullSource(sourceId) {
        SearchdController.selectFullSource(sourceId);
        if (sourceId === "applications") {
            LauncherController.requestFilter(
                SearchdController.fullQueryText
            );
        } else {
            LauncherController.cancelPendingQuery();
        }
    }

    screen: modelData
    visible: root.presented
    color: "transparent"
    aboveWindows: true
    focusable: root.presented
    exclusionMode: ExclusionMode.Ignore

    anchors {
        top: true
        bottom: true
        left: true
        right: true
    }

    surfaceFormat.opaque: false

    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.namespace: "hyprshelld:launcher"
    WlrLayershell.keyboardFocus: root.presented
        ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.None

    mask: Region {
        item: root.activePanel
        radius: root.searchBarMode
            ? searchBarPanel.renderedOuterCornerRadius
            : launcherPanel.renderedOuterCornerRadius
    }

    function dismissIfFocusLost() {
        if (root.presented && focusGrab.active && root.hadKeyboardFocus
                && !root.windowActive)
            root.dismissRequested("focus-lost");
    }

    onPresentedChanged: {
        root.hadKeyboardFocus = root.presented && root.windowActive;
        if (root.presented)
            Qt.callLater(root.focusActivePanel);
    }
    // Hyprland can transfer the keyboard when another layer disappears
    // without clearing this window's focus grab.
    onWindowActiveChanged: {
        if (!root.presented)
            return;
        if (root.windowActive)
            root.hadKeyboardFocus = true;
        else if (root.hadKeyboardFocus)
            Qt.callLater(root.dismissIfFocusLost);
    }
    onSurfaceModeChanged: {
        if (root.presented)
            Qt.callLater(root.focusActivePanel);
    }

    onClosed: {
        if (root.presented)
            root.dismissRequested("surface-closed");
    }

    HyprlandFocusGrab {
        id: focusGrab

        windows: [root]
        active: root.presented

        onCleared: {
            if (root.presented)
                root.dismissRequested("focus-lost");
        }
    }

    LauncherPanel {
        id: launcherPanel

        visible: !root.searchBarMode
        anchors.centerIn: parent
        // implicitWidth/Height already include the complete outer border ring,
        // so the output clamp reserves it instead of shrinking the body later.
        width: Math.max(0, Math.min(
            launcherPanel.implicitWidth,
            root.width - root.panelHorizontalMargin * 2
        ))
        height: Math.max(0, Math.min(
            launcherPanel.implicitHeight,
            root.height - root.panelVerticalMargin * 2
        ))

        categoryModel: LauncherController.categoryModel
        applicationModel: LauncherController.applicationModel
        actionModel: LauncherController.actionModel
        fileModel: SearchdController.fullFileModel
        folderModel: SearchdController.fullFolderModel
        settingsModel: SearchdController.fullSettingsModel
        webModel: SearchdController.fullWebModel
        shellBorderEnabled: ConfigClient.shellBorderEnabled
        shellBorderWidth: ConfigClient.shellBorderWidth
        selectedSourceId: SearchdController.selectedFullSourceId
        selectedCategoryId: LauncherController.selectedCategoryId
        selectedDesktopId: LauncherController.selectedDesktopId
        selectedApplicationIndex:
            LauncherController.selectedApplicationIndex
        selectedResultId: SearchdController.selectedFullResultId
        filterText: SearchdController.fullQueryText
        catalogStatus: LauncherController.catalogStatus
        catalogErrorCode: LauncherController.catalogErrorCode
        fileStatus: SearchdController.filesystemStatus
        folderStatus: SearchdController.filesystemStatus
        settingsStatus: SearchdController.settingsStatus
        webStatus: SearchdController.webStatus
        queryPending: LauncherController.queryPending
        queryErrorText: LauncherController.queryErrorText
        fileQueryPending: SearchdController.fullFileQueryPending
        folderQueryPending: SearchdController.fullFolderQueryPending
        settingsQueryPending: SearchdController.fullSettingsQueryPending
        webQueryPending: SearchdController.fullWebQueryPending
        fileErrorText: SearchdController.fullFileErrorText
        folderErrorText: SearchdController.fullFolderErrorText
        settingsErrorText: SearchdController.fullSettingsErrorText
        webErrorText: SearchdController.fullWebErrorText
        actionsPending: LauncherController.actionsPending
        actionErrorText: LauncherController.actionErrorText
        activationPendingDesktopId:
            LauncherController.activationPendingDesktopId
        activationPendingResultId:
            SearchdController.activationPendingResultId
        activationStatus: LauncherController.activationStatus
        resultActivationErrorText:
            SearchdController.fullActivationErrorText
        applicationResultsEnabled:
            SearchdController.applicationResultsEnabled
        filesystemResultsEnabled:
            SearchdController.filesystemResultsEnabled

        onSourceRequested: sourceId => root.selectFullSource(sourceId)
        onFilterRequested: text => root.requestFullFilter(text)
        onCategoryRequested: categoryId =>
            LauncherController.selectCategory(categoryId)
        onSelectionRequested: desktopId =>
            LauncherController.selectApplication(desktopId)
        onActionsRequested: desktopId =>
            LauncherController.requestActions(desktopId)
        // Quickshell 0.3 exposes no compositor-issued XDG activation token.
        // Search1 deliberately accepts an empty optional token; its typed
        // path and GIO launch context already preserve a nonempty token when a
        // future surface-host API can provide one.
        onActivateRequested: (desktopId, actionId) =>
            LauncherController.activate(desktopId, actionId, "")
        onResultSelectionRequested: (resultId, resultKind) =>
            SearchdController.selectFullResult(resultId, resultKind)
        onResultActivationRequested: (resultId, resultKind, actionId) =>
            SearchdController.activateResult(
                resultId,
                resultKind,
                actionId,
                ""
            )
        onSourceRetryRequested: sourceId =>
            SearchdController.retryProvider(sourceId)
        onRetryRequested: LauncherController.refreshCatalog()
        onDismissRequested: root.dismissRequested("escape")
    }

    SearchBarPanel {
        id: searchBarPanel

        visible: root.searchBarMode
        anchors.centerIn: parent
        width: Math.max(0, Math.min(
            searchBarPanel.implicitWidth,
            root.width - root.panelHorizontalMargin * 2
        ))
        height: Math.max(0, Math.min(
            searchBarPanel.implicitHeight,
            root.height - root.panelVerticalMargin * 2
        ))

        applicationModel: SearchdController.compactApplicationModel
        fileModel: SearchdController.compactFileModel
        folderModel: SearchdController.compactFolderModel
        webModel: SearchdController.compactWebModel
        shellBorderEnabled: ConfigClient.shellBorderEnabled
        shellBorderWidth: ConfigClient.shellBorderWidth
        queryText: SearchdController.compactQueryText
        selectedResultId: SearchdController.selectedCompactResultId
        selectedResultKind: SearchdController.selectedCompactResultKind
        applicationResultsEnabled:
            SearchdController.applicationResultsEnabled
        fileResultsEnabled: SearchdController.filesystemResultsEnabled
        folderResultsEnabled: SearchdController.filesystemResultsEnabled
        webResultsEnabled: SearchdController.webResultsEnabled
        applicationStatus: SearchdController.applicationStatus
        fileStatus: SearchdController.filesystemStatus
        folderStatus: SearchdController.filesystemStatus
        webStatus: SearchdController.webStatus
        applicationQueryPending:
            SearchdController.compactApplicationQueryPending
        fileQueryPending: SearchdController.compactFileQueryPending
        folderQueryPending: SearchdController.compactFolderQueryPending
        webQueryPending: SearchdController.compactWebQueryPending
        applicationErrorText:
            SearchdController.compactApplicationErrorText
        fileErrorText: SearchdController.compactFileErrorText
        folderErrorText: SearchdController.compactFolderErrorText
        webErrorText: SearchdController.compactWebErrorText
        activationPendingResultId:
            SearchdController.activationPendingResultId
        activationErrorText:
            SearchdController.compactActivationErrorText

        onQueryRequested: text =>
            SearchdController.requestCompactQuery(text)
        onResultSelectionRequested: (resultId, resultKind) =>
            SearchdController.selectCompactResult(resultId, resultKind)
        onResultActivationRequested: (resultId, resultKind, actionId) =>
            SearchdController.activateResult(
                resultId,
                resultKind,
                actionId,
                ""
            )
        onProviderRetryRequested: providerId =>
            SearchdController.retryProvider(providerId)
        onDismissRequested: root.dismissRequested("escape")
    }
}
