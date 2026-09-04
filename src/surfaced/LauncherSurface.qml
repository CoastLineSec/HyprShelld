pragma ComponentBehavior: Bound

import QtQuick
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

    readonly property string outputName: root.modelData
        ? root.modelData.name : ""
    readonly property int panelHorizontalMargin: root.width < 420 ? 8 : 24
    readonly property int panelVerticalMargin: root.height < 500 ? 8 : 32

    signal dismissRequested(string reason)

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
        item: launcherPanel
        radius: launcherPanel.renderedOuterCornerRadius
    }

    onPresentedChanged: {
        if (root.presented)
            Qt.callLater(launcherPanel.focusFilter);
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
        shellBorderEnabled: ConfigClient.shellBorderEnabled
        shellBorderWidth: ConfigClient.shellBorderWidth
        selectedCategoryId: LauncherController.selectedCategoryId
        selectedDesktopId: LauncherController.selectedDesktopId
        selectedApplicationIndex:
            LauncherController.selectedApplicationIndex
        filterText: LauncherController.filterText
        catalogStatus: LauncherController.catalogStatus
        catalogErrorCode: LauncherController.catalogErrorCode
        queryPending: LauncherController.queryPending
        queryErrorText: LauncherController.queryErrorText
        actionsPending: LauncherController.actionsPending
        actionErrorText: LauncherController.actionErrorText
        activationPendingDesktopId:
            LauncherController.activationPendingDesktopId
        activationStatus: LauncherController.activationStatus

        onFilterRequested: text =>
            LauncherController.requestFilter(text)
        onCategoryRequested: categoryId =>
            LauncherController.selectCategory(categoryId)
        onSelectionRequested: desktopId =>
            LauncherController.selectApplication(desktopId)
        onActionsRequested: desktopId =>
            LauncherController.requestActions(desktopId)
        // Quickshell 0.3 exposes no compositor-issued XDG activation token.
        // Launcher1 deliberately accepts an empty optional token; its typed
        // path and GIO launch context already preserve a nonempty token when a
        // future surface-host API can provide one.
        onActivateRequested: (desktopId, actionId) =>
            LauncherController.activate(desktopId, actionId, "")
        onRetryRequested: LauncherController.refreshCatalog()
        onDismissRequested: root.dismissRequested("escape")
    }
}
