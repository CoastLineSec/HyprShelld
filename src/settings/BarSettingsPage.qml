import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "BarWidgetOrder.js" as WidgetOrder

Page {
    id: root
    property var desktop: null
    readonly property int editingBarHeight: heightControl.previewValue
    readonly property alias navigationViewport: barOptionsScrollView.contentItem

    required property string barAttachmentMode
    required property bool barAttachmentModeSupported
    property string standaloneBarOutput: ""
    property string standaloneDockOutput: ""
    property string standaloneBarEdge: "top"
    property bool standaloneBarEdgeSupported: false
    property string standaloneBarVisibilityMode: "always"
    property bool standaloneBarVisibilityModeSupported: false
    property bool standaloneBarAutoHideSupported: false
    readonly property bool barVisibilitySupported:
        standaloneBarVisibilityModeSupported || standaloneBarAutoHideSupported
    property string standaloneBarVisibilityModeError: ""
    signal standaloneBarVisibilityModeRequested(string mode)
    property var standaloneBarConflicts: ({})
    property string connectedFrameBarEdge: "top"
    property string connectedFrameDockEdge: "bottom"
    property string dockVisibilityMode: "always"
    signal standaloneBarEdgeRequested(string edge)
    property string standaloneDockEdge: "bottom"
    property string connectedFrameOutput: ""
    readonly property bool standaloneDockOnPreview: !standaloneDockOutput || standaloneDockOutput === previewOutputName
    property bool standaloneBarOutputSupported: false
    property string previewOutputName: Screen.name
    property alias connectedOutputNames: barOutputPicker.connectedOutputNames
    signal standaloneBarOutputRequested(string output)
    required property int barHeight
    required property int minimumBarHeight
    required property int maximumBarHeight
    required property int defaultBarHeight
    required property bool shellBorderEnabled
    required property int shellBorderWidth
    required property int shellBorderRadius
    required property bool syncHyprlandWindowBorders
    required property int shellInnerSpacing
    required property int shellOuterSpacing
    required property bool syncHyprlandWindowSpacing
    required property bool workspaceShowIdentifiers
    required property bool workspaceShowNames
    required property bool workspaceShowApplications
    required property int workspaceMaximumApplications
    required property bool workspaceOccupiedOnly
    required property string workspaceScrollMode
    property bool coreServiceAvailable: false
    property bool coreBusy: false
    property string coreErrorText: ""
    property var trayPreferences: ({})
    property bool trayPreferencesSupported: false
    property string trayErrorText: ""
    signal trayAppearanceRequested(int limit, int spacing, string expansion, string tint, int strength)
    signal trayOrganizationRequested(var order, var hidden, var expectedOrder, var expectedHidden)
    signal trayResetRequested()
    property string coreRecoveryState: ""
    property bool componentServiceAvailable: false
    property bool componentCatalogAvailable: false
    property bool componentWritable: false
    property var widgetSnapshot: null
    property var widgetCatalog: []
    readonly property var widgetOrder: componentServiceAvailable && componentCatalogAvailable
        ? WidgetOrder.describe(widgetSnapshot, widgetCatalog) : null
    // Only the read-only preview sees open editors. Drag, save and recovery
    // continue to work from the saved snapshot and its original revision.
    readonly property var previewWidgetOrder: {
        if (!widgetOrder)
            return null;
        const editor = [clockEditor, deviceEditor, networkEditor, privacyEditor]
            .find(candidate => candidate?.visible && candidate.instanceId && !candidate.stale && candidate.validDraft);
        if (!editor)
            return widgetOrder;
        const regions = {};
        for (const name of ["start", "center", "end"]) {
            regions[name] = widgetOrder[name].map(row => row.id === editor.instanceId
                ? Object.assign({}, row, {settings: editor.draft}) : row);
        }
        return Object.assign({}, widgetOrder, regions);
    }
    signal widgetOrderSaveRequested(var snapshot)
    signal bluetoothSettingsRequested()
    property var connectedInputDevices: null
    property bool inputDeviceDiscoveryBusy: false
    property bool keyboardRefreshAvailable: false
    signal refreshConnectedInputDevicesRequested()
    signal keyboardProfilesRequested()
    signal powerSettingsRequested(string instanceId)
    property bool workspaceInstanceAvailable: false
    property bool workspaceFeatureAvailable: workspaceInstanceAvailable
    property bool workspaceFeatureEnabled: true
    property bool workspacePreviewEnabled:
        workspaceFeatureAvailable && workspaceFeatureEnabled
    property bool componentBusy: false
    property string componentErrorText: ""
    property string componentRecoveryState: ""
    property bool previewAnimationsEnabled: true
    property bool timeShowSeconds: false
    property bool fallbackClockVisible: false
    property real contentTopMargin: SettingsMetrics.pageTop
    property bool borderDraftEnabled: shellBorderEnabled
    property int borderDraftWidth: shellBorderWidth
    property int borderDraftRadius: shellBorderRadius
    property bool borderDraftSync: syncHyprlandWindowBorders
    property int spacingDraftInner: shellInnerSpacing
    property int spacingDraftOuter: shellOuterSpacing
    property bool spacingDraftSync: syncHyprlandWindowSpacing
    property bool connectedFrameEnabled: false
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius
    property var dockPins: []
    property int dockIconSize: FrameGeometry.dockIconSize
    property int dockItemSpacing: FrameGeometry.defaultDock.itemSpacing
    property bool dockVisible: false
    property bool dockEnabled: dockVisible
    property bool previewMaximized: false
    readonly property bool compactPreview:
        root.width < 560 || root.height < 640
    readonly property bool defaultShellBorderEnabled: true
    readonly property int defaultShellBorderWidth: 1
    readonly property int defaultShellBorderRadius: 19
    readonly property bool defaultSyncHyprlandWindowBorders: true
    readonly property int defaultShellInnerSpacing: 8
    readonly property int defaultShellOuterSpacing: 12
    readonly property bool defaultSyncHyprlandWindowSpacing: true
    readonly property bool borderDraftDirty:
        borderDraftEnabled !== defaultShellBorderEnabled
        || borderDraftWidth !== defaultShellBorderWidth
        || borderDraftRadius !== defaultShellBorderRadius
        || borderDraftSync !== defaultSyncHyprlandWindowBorders
    readonly property bool spacingDraftDirty:
        spacingDraftInner !== defaultShellInnerSpacing
        || spacingDraftOuter !== defaultShellOuterSpacing
        || spacingDraftSync !== defaultSyncHyprlandWindowSpacing

    readonly property string coreRecoveryMessage: {
        if (coreRecoveryState === "recovered")
            return qsTr("Your bar settings were restored from their last known good copy because the main settings file could not be read.");
        if (coreRecoveryState === "defaulted")
            return qsTr("Your bar settings could not be recovered, so their safe defaults are in use. Review them before continuing.");
        return "";
    }
    readonly property string componentRecoveryMessage: {
        if (componentRecoveryState === "recovered")
            return qsTr("Your workspace choices were restored from their last known good copy because the main component settings file could not be read.");
        if (componentRecoveryState === "defaulted")
            return qsTr("Your workspace choices could not be recovered, so safe defaults are in use. Review them before continuing.");
        return "";
    }
    readonly property string componentWarningMessage: {
        if (componentRecoveryState === "unsupported") {
            return componentServiceAvailable
                ? qsTr("Workspace settings have a protected newer-format recovery copy. The current choices remain visible but read-only so HyprShelld does not overwrite it.")
                : qsTr("Workspace settings use a newer format that this HyprShelld version cannot read. The file is preserved, and core Bar changes remain available.");
        }
        if (!componentServiceAvailable)
            return qsTr("Workspace settings are unavailable. Their displayed values may be stale, and workspace changes are disabled until the component settings reconnect.");
        if (!componentCatalogAvailable)
            return qsTr("The component catalog is unavailable. Core Bar changes still work, but workspace changes are disabled until the catalog reconnects.");
        if (!componentWritable)
            return qsTr("Workspace settings are currently read-only. Core Bar changes remain available.");
        if (!workspaceInstanceAvailable)
            return qsTr("The built-in workspace switcher configuration is unavailable. Core Bar changes remain available.");
        if (!workspaceFeatureAvailable)
            return qsTr("The built-in workspace switcher placement is unavailable. Its settings remain read-only, and core Bar changes remain available.");
        return "";
    }
    readonly property bool coreServiceWarningVisible:
        !coreServiceAvailable
    readonly property bool componentServiceWarningVisible:
        componentWarningMessage.length > 0
    readonly property bool coreRecoveryWarningVisible:
        coreRecoveryMessage.length > 0
    readonly property bool componentRecoveryWarningVisible:
        componentRecoveryMessage.length > 0
    readonly property bool coreConfigurationErrorVisible:
        coreErrorText.length > 0
    readonly property bool componentConfigurationErrorVisible:
        componentErrorText.length > 0
    readonly property bool coreControlsEnabled:
        coreServiceAvailable && !coreBusy
    readonly property bool workspaceControlsEnabled:
        componentServiceAvailable
        && componentCatalogAvailable
        && componentWritable
        && workspaceInstanceAvailable
        && workspaceFeatureAvailable
        && workspaceFeatureEnabled
        && !componentBusy

    signal barAttachmentModeRequested(string mode)
    signal resetBarAttachmentModeRequested()
    signal barHeightRequested(int height)
    signal resetBarHeightRequested()
    signal sharedBorderRequested(
        bool enabled,
        int width,
        int radius,
        bool syncHyprlandWindowBorders
    )
    signal resetSharedBorderRequested()
    signal sharedSpacingRequested(
        int innerSpacing,
        int outerSpacing,
        bool syncHyprlandWindowSpacing
    )
    signal resetSharedSpacingRequested()
    signal workspaceSwitcherRequested(
        bool showIdentifiers,
        bool showNames,
        bool showApplications,
        int maximumApplications,
        bool occupiedOnly,
        string scrollMode
    )
    signal resetWorkspaceSwitcherRequested()

    function synchronizeBorderDraft() {
        root.borderDraftEnabled = root.shellBorderEnabled;
        root.borderDraftWidth = root.shellBorderWidth;
        root.borderDraftRadius = root.shellBorderRadius;
        root.borderDraftSync = root.syncHyprlandWindowBorders;
    }

    function requestSharedBorder(enabled, width, radius, sync) {
        if (!root.coreControlsEnabled) {
            root.synchronizeBorderDraft();
            return;
        }

        root.borderDraftEnabled = enabled;
        root.borderDraftWidth = Math.max(0, Math.min(20, width));
        root.borderDraftRadius = Math.max(0, Math.min(20, radius));
        root.borderDraftSync = sync;
        root.sharedBorderRequested(
            root.borderDraftEnabled,
            root.borderDraftWidth,
            root.borderDraftRadius,
            root.borderDraftSync
        );
    }

    function resetSharedBorder() {
        if (!root.coreControlsEnabled)
            return;

        root.borderDraftEnabled = root.defaultShellBorderEnabled;
        root.borderDraftWidth = root.defaultShellBorderWidth;
        root.borderDraftRadius = root.defaultShellBorderRadius;
        root.borderDraftSync = root.defaultSyncHyprlandWindowBorders;
        root.resetSharedBorderRequested();
    }

    function revealPlacement() {
        barOptionsScrollView.revealTarget(standaloneBarPlacement.pickerControl);
    }

    function revealWidgets() {
        barOptionsScrollView.revealTarget(widgetOrderCard);
    }

    function revealTray() {
        barOptionsScrollView.revealTarget(traySettings);
    }

    function revealSharedBorderSettings() {
        const flickable = barOptionsScrollView.contentItem as Flickable;
        if (!flickable)
            return;
        const maximumContentY = Math.max(
            0,
            barOptionsScrollView.contentHeight
                - barOptionsScrollView.availableHeight
        );
        flickable.contentY = Math.max(0, Math.min(
            maximumContentY,
            sharedBorderSettingsCard.y - 12
        ));
        shellBorderEnabledControl.forceActiveFocus();
    }

    function synchronizeSpacingDraft() {
        root.spacingDraftInner = root.shellInnerSpacing;
        root.spacingDraftOuter = root.shellOuterSpacing;
        root.spacingDraftSync = root.syncHyprlandWindowSpacing;
    }

    function requestSharedSpacing(innerSpacing, outerSpacing, sync) {
        if (!root.coreControlsEnabled) {
            root.synchronizeSpacingDraft();
            return;
        }

        root.spacingDraftInner = Math.max(0, Math.min(32, innerSpacing));
        root.spacingDraftOuter = Math.max(0, Math.min(32, outerSpacing));
        root.spacingDraftSync = sync;
        root.sharedSpacingRequested(
            root.spacingDraftInner,
            root.spacingDraftOuter,
            root.spacingDraftSync
        );
    }

    function resetSharedSpacing() {
        if (!root.coreControlsEnabled)
            return;

        root.spacingDraftInner = root.defaultShellInnerSpacing;
        root.spacingDraftOuter = root.defaultShellOuterSpacing;
        root.spacingDraftSync = root.defaultSyncHyprlandWindowSpacing;
        root.resetSharedSpacingRequested();
    }

    onShellBorderEnabledChanged: {
        if (!root.coreBusy)
            root.synchronizeBorderDraft();
    }
    onShellBorderWidthChanged: {
        if (!root.coreBusy)
            root.synchronizeBorderDraft();
    }
    onShellBorderRadiusChanged: {
        if (!root.coreBusy)
            root.synchronizeBorderDraft();
    }
    onSyncHyprlandWindowBordersChanged: {
        if (!root.coreBusy)
            root.synchronizeBorderDraft();
    }
    onShellInnerSpacingChanged: {
        if (!root.coreBusy)
            root.synchronizeSpacingDraft();
    }
    onShellOuterSpacingChanged: {
        if (!root.coreBusy)
            root.synchronizeSpacingDraft();
    }
    onSyncHyprlandWindowSpacingChanged: {
        if (!root.coreBusy)
            root.synchronizeSpacingDraft();
    }
    onCoreBusyChanged: {
        if (!root.coreBusy) {
            root.synchronizeBorderDraft();
            root.synchronizeSpacingDraft();
        }
    }

    Component.onCompleted: {
        root.synchronizeBorderDraft();
        root.synchronizeSpacingDraft();
    }

    background: Rectangle {
        color: root.palette.window
    }

    function widgetEditorRow(id, factory) {
        if (!id || !widgetOrder)
            return null;
        for (const region of ["start", "center", "end"]) {
            const row = widgetOrder[region].find(entry => entry.id === id && entry.factory === factory);
            if (row)
                return row;
        }
        return null;
    }

    function widgetDefinitions(id) {
        if (!id)
            return [];
        const componentId = widgetSnapshot?.instances?.[id]?.componentId;
        return Array.from(widgetCatalog || []).find(entry => entry.id === componentId)?.settingsDefinitions || [];
    }

    function saveWidgetSettings(id, settings) {
        const next = JSON.parse(JSON.stringify(widgetSnapshot));
        next.instances[id].settings = settings;
        widgetOrderSaveRequested(next);
    }

    BarTimeWidgetDialog {
        id: clockEditor
        readonly property var clockRow: root.widgetEditorRow(instanceId, "time")

        definitions: root.widgetDefinitions(instanceId)
        savedSettings: clockRow?.settings ?? null
        writable: !!clockRow?.available && !root.widgetOrder?.protectedLayout && root.componentWritable
        busy: root.componentBusy
        errorText: root.componentErrorText
        vertical: barPreview.verticalBar
        barHeight: barPreview.barHeight
        showSeconds: root.timeShowSeconds
        onSettingsRequested: settings => root.saveWidgetSettings(instanceId, settings)
    }

    BarDeviceWidgetDialog {
        id: deviceEditor
        factory: ""
        readonly property var row: root.widgetEditorRow(instanceId, factory)

        connectedInputDevices: root.connectedInputDevices
        checkingKeyboards: root.inputDeviceDiscoveryBusy
        canRefreshKeyboards: root.keyboardRefreshAvailable && !checkingKeyboards
        onRefreshKeyboardsRequested: root.refreshConnectedInputDevicesRequested()
        definitions: root.widgetDefinitions(instanceId)
        savedSettings: row?.settings ?? null
        writable: !!row?.available && !root.widgetOrder?.protectedLayout && root.componentWritable
        busy: root.componentBusy
        errorText: root.componentErrorText
        barEdge: barPreview.barEdge
        barHeight: barPreview.barHeight
        onSettingsRequested: settings => root.saveWidgetSettings(instanceId, settings)
    }

    BarPrivacyWidgetDialog {
        id: privacyEditor
        readonly property var row: root.widgetEditorRow(instanceId, "privacy-indicator")

        definitions: root.widgetDefinitions(instanceId)
        savedSettings: row?.settings ?? null
        writable: !!row?.available && !root.widgetOrder?.protectedLayout && root.componentWritable
        busy: root.componentBusy
        errorText: root.componentErrorText
        barEdge: barPreview.barEdge
        barHeight: barPreview.barHeight
        onSettingsRequested: settings => root.saveWidgetSettings(instanceId, settings)
    }

    BarNetworkWidgetDialog {
        id: networkEditor
        readonly property var row: root.widgetEditorRow(instanceId, "network")

        definitions: root.widgetDefinitions(instanceId)
        savedSettings: row?.settings ?? null
        writable: !!row?.available && !root.widgetOrder?.protectedLayout && root.componentWritable
        busy: root.componentBusy
        errorText: root.componentErrorText
        barEdge: barPreview.barEdge
        barHeight: barPreview.barHeight
        onSettingsRequested: settings => root.saveWidgetSettings(instanceId, settings)
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.topMargin: root.compactPreview
            ? Math.min(root.contentTopMargin, 12)
            : root.contentTopMargin
        spacing: root.compactPreview ? Math.min(12, SettingsMetrics.sectionGap) : SettingsMetrics.sectionGap

        Item {
            Layout.fillWidth: true
            Layout.preferredHeight: stickyPreview.implicitHeight
            Layout.minimumHeight: stickyPreview.implicitHeight

            ColumnLayout {
                id: stickyPreview

                objectName: "barStickyPreview"
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.max(0, Math.min(parent.width - 2 * SettingsMetrics.pageInset, 980))
                spacing: root.compactPreview ? 2 : 10

                GridLayout {
                    Layout.fillWidth: true
                    columns: width < 450 ? 1 : 2
                    rowSpacing: 0
                    columnSpacing: 12

                    RowLayout {
                        Layout.fillWidth: true

                        Label {
                            Layout.fillWidth: true
                            text: root.previewOutputName && (root.standaloneBarOutput || root.standaloneDockOutput || root.connectedFrameOutput)
                                ? qsTr("Sample activity · %1").arg(root.previewOutputName)
                                : qsTr("Sample activity")
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            Layout.minimumWidth: 0
                            color: root.palette.text
                            font.pixelSize: SettingsMetrics.headingSize
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }

                        Label {
                            text: qsTr("%1 px").arg(heightControl.previewValue)
                            color: root.palette.placeholderText
                            font.pixelSize: 12
                        }
                    }

                    RowLayout {
                        ShellComboBox {
                            id: previewLayout
                            objectName: "barPreviewLayout"
                            implicitContentWidthPolicy: ComboBox.WidestText
                            implicitHeight: Math.max(44, implicitBackgroundHeight,
                                implicitContentHeight + topPadding + bottomPadding)
                            Accessible.name: qsTr("Desktop preview layout")
                            textRole: "label"
                            valueRole: "layout"
                            model: [
                                { label: qsTr("Current layout"), layout: "current" },
                                { label: qsTr("Demo · Bar only"), layout: "bar" },
                                { label: qsTr("Demo · Bar and dock"), layout: "bar-dock" },
                                { label: qsTr("Demo · Frame"), layout: "frame" }
                            ]
                        }

                        ShellCheckBox {
                            objectName: "previewMaximizedWindow"
                            implicitHeight: Math.max(44, implicitBackgroundHeight,
                                implicitContentHeight + topPadding + bottomPadding)
                            checked: root.previewMaximized
                            text: qsTr("Maximized")
                            Accessible.name: qsTr("Preview a maximized window")
                            onClicked: root.previewMaximized = checked
                        }
                    }
                }

                RowLayout {
                    Layout.alignment: Qt.AlignRight
                    readonly property bool canMoveWindow: barPreview.barVisible && !barPreview.connectedFrameEnabled
                        && !root.previewMaximized && barPreview.standaloneBarVisibilityMode === "dodge"
                    id: previewInteractions
                    visible: canMoveWindow || barPreview.barWouldHide

                    ShellCheckBox {
                        id: moveWindow
                        objectName: "previewWindowOverBar"
                        visible: previewInteractions.canMoveWindow
                        text: qsTr("Overlap bar")
                        Accessible.name: qsTr("Move the preview window across the bar")
                        implicitHeight: Math.max(44, implicitBackgroundHeight,
                            implicitContentHeight + topPadding + bottomPadding)
                    }
                    ShellCheckBox {
                        id: revealBar
                        objectName: "previewRevealBar"
                        visible: barPreview.barWouldHide
                        implicitHeight: Math.max(44, implicitBackgroundHeight,
                            implicitContentHeight + topPadding + bottomPadding)
                        text: qsTr("Reveal bar")
                        Accessible.name: qsTr("Reveal the bar in the preview")
                    }
                }

                BarPreview {
                    id: barPreview

                    objectName: "barPreview"
                    desktop: root.desktop
                    // Keep the saved layout as the baseline in deliberate demo modes.
                    currentLayout: !!root.desktop && previewLayout.currentValue === "current"
                    widgetOrder: currentLayout ? root.previewWidgetOrder : root.widgetOrder
                    trayPreferences: traySettings.previewPreferences
                    Layout.fillWidth: true
                    // Preserve the live preview while leaving room for a
                    // setting when the navigation header reduces page height.
                    Layout.preferredHeight: Math.min(implicitHeight, Math.max(112,
                        root.height - 194 - (previewInteractions.visible ? 46 : 0)))
                    Layout.minimumHeight: Layout.preferredHeight
                    barHeight: heightControl.previewValue
                    standaloneBarVisibilityMode: root.coreServiceAvailable && root.barVisibilitySupported
                        ? root.standaloneBarVisibilityMode : "always"
                    floatingWindowOverBar: previewInteractions.canMoveWindow && moveWindow.checked
                    previewBarRevealed: revealBar.checked
                    shellBorderEnabled: root.borderDraftEnabled
                    shellBorderWidth: root.borderDraftWidth
                    shellBorderRadius: root.borderDraftRadius
                    shellInnerSpacing: root.spacingDraftInner
                    shellOuterSpacing: root.spacingDraftOuter
                    readonly property bool demoBarAndDock: previewLayout.currentValue === "bar-dock"
                    connectedFrameEnabled: previewLayout.currentValue === "frame"
                        || (previewLayout.currentValue === "current"
                            && FrameGeometry.appliesToOutput(root.connectedFrameEnabled, root.connectedFrameOutput, root.previewOutputName))
                    barVisible: demoBarAndDock || connectedFrameEnabled || !root.standaloneBarOutput
                        || root.standaloneBarOutput === root.previewOutputName
                    railThickness: root.desktop?.railThickness ?? root.railThickness
                    innerRadius: root.desktop?.innerRadius ?? root.innerRadius
                    barEdge: connectedFrameEnabled ? root.connectedFrameBarEdge : root.standaloneBarEdge
                    // Assignments on different displays can share an edge. The demo has one display.
                    dockEdge: connectedFrameEnabled ? root.connectedFrameDockEdge
                        : demoBarAndDock && barEdge === root.standaloneDockEdge
                            ? ({ top: "bottom", bottom: "top", left: "right", right: "left" })[barEdge]
                            : root.standaloneDockEdge
                    visibilityMode: root.dockVisibilityMode
                    dockPins: root.dockPins
                    dockIconSize: root.desktop?.dockSize ?? root.dockIconSize
                    dockItemSpacing: root.desktop?.dockSpacing ?? root.dockItemSpacing
                    dockVisible: demoBarAndDock || (previewLayout.currentValue !== "bar" && root.dockEnabled
                        && root.dockVisible && (connectedFrameEnabled || root.standaloneDockOnPreview))
                    samplePlacement: previewPosition.currentValue ?? "right"
                    attachmentMode: root.barAttachmentMode
                    maximizedWindow: root.previewMaximized
                    adjusting: heightControl.adjusting
                    configurationAvailable: root.coreServiceAvailable
                    timeComponentEnabled: root.fallbackClockVisible
                    timeShowSeconds: root.timeShowSeconds
                    animationsEnabled: root.previewAnimationsEnabled
                    workspaceShowIdentifiers:
                        root.workspaceShowIdentifiers
                    workspaceShowNames: root.workspaceShowNames
                    workspaceShowApplications:
                        root.workspaceShowApplications
                    workspaceMaximumApplications:
                        root.workspaceMaximumApplications
                    workspaceOccupiedOnly: root.workspaceOccupiedOnly
                    workspaceScrollMode: root.workspaceScrollMode
                    workspaceComponentEnabled:
                        root.workspacePreviewEnabled
                }
            }
        }

        SettingsScrollView {
            id: barOptionsScrollView

            objectName: "barOptionsScrollView"
            Layout.fillWidth: true
            Layout.fillHeight: true
            contentWidth: availableWidth
            clip: true

            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                objectName: "barOptionsContent"
                x: Math.max(SettingsMetrics.pageInset, (root.width - width) / 2)
                width: Math.max(0, Math.min(root.width - 2 * SettingsMetrics.pageInset, 980))
                spacing: SettingsMetrics.sectionGap

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 16

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

                        Label {
                            text: qsTr("Bar")
                            color: root.palette.windowText
                            font.pixelSize: SettingsMetrics.titleSize
                            font.weight: SettingsMetrics.titleWeight
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Choose where the bar appears and how it uses space.")
                            color: root.palette.placeholderText
                            font.pixelSize: 14
                            wrapMode: Text.Wrap
                        }
                    }

                    Rectangle {
                        Layout.preferredWidth: liveStatusLabel.implicitWidth + 34
                        Layout.preferredHeight: 34
                        radius: 17
                        color: Qt.rgba(
                            root.palette.highlight.r,
                            root.palette.highlight.g,
                            root.palette.highlight.b,
                            0.12
                        )
                        border.color: Qt.rgba(
                            root.palette.highlight.r,
                            root.palette.highlight.g,
                            root.palette.highlight.b,
                            0.36
                        )

                        RowLayout {
                            anchors.centerIn: parent
                            spacing: 7

                            Rectangle {
                                Layout.preferredWidth: 7
                                Layout.preferredHeight: 7
                                radius: width / 2
                                color: root.palette.highlight
                            }

                            Label {
                                id: liveStatusLabel

                                text: barPreview.currentLayout && root.previewWidgetOrder !== root.widgetOrder
                                    ? qsTr("Widget draft") : qsTr("Interactive preview")
                                color: root.palette.text
                                font.pixelSize: 12
                            }
                        }
                    }
                }

                GridLayout {
                    id: previewOptions
                    visible: barPreview.barVisible
                    Layout.fillWidth: true
                    columns: width < 400 ? 2 : 3
                    columnSpacing: 10

                    Label {
                        text: qsTr("Preview widget position")
                        color: root.palette.text
                    }
                    ShellComboBox {
                        id: previewPosition
                        objectName: "previewWidgetPosition"
                        Accessible.name: qsTr("Preview widget position")
                        textRole: "label"
                        valueRole: "side"
                        currentIndex: 2
                        model: [
                            { label: qsTr("Start"), side: "left" },
                            { label: qsTr("Center"), side: "center" },
                            { label: qsTr("End"), side: "right" }
                        ]
                    }
                    ShellButton {
                        objectName: "previewFrameNotification"
                        visible: barPreview.connectedFrameEnabled
                        Layout.columnSpan: previewOptions.columns === 2 ? 2 : 1
                        text: barPreview.notificationOpen ? qsTr("Hide notification") : qsTr("Preview notification")
                        onClicked: barPreview.toggleNotification()
                    }
                }

                Frame {
                    id: coreServiceWarning

                    objectName: "coreServiceWarning"
                    Layout.fillWidth: true
                    visible: root.coreServiceWarningVisible
                    padding: 16

                    background: Rectangle {
                        color: ShellTheme.warningContainer
                        radius: 12
                        border.color: ShellTheme.warningOutline
                    }

                    Label {
                        anchors.fill: parent
                        text: qsTr("Bar settings are unavailable. The displayed bar preferences may be stale, and core Bar changes are disabled until settings reconnect.")
                        color: ShellTheme.warningContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                }

                Frame {
                    id: componentServiceWarning

                    objectName: "componentServiceWarning"
                    Layout.fillWidth: true
                    visible: root.componentServiceWarningVisible
                    padding: 16

                    background: Rectangle {
                        color: ShellTheme.warningContainer
                        radius: 12
                        border.color: ShellTheme.warningOutline
                    }

                    Label {
                        objectName: "componentServiceWarningLabel"
                        anchors.fill: parent
                        text: root.componentWarningMessage
                        color: ShellTheme.warningContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                }

                Frame {
                    id: coreRecoveryWarning

                    objectName: "coreRecoveryWarning"
                    Layout.fillWidth: true
                    visible: root.coreRecoveryWarningVisible
                    padding: 16

                    background: Rectangle {
                        color: root.coreRecoveryState === "defaulted"
                            ? ShellTheme.errorContainer
                            : ShellTheme.infoContainer
                        radius: 12
                        border.color: root.coreRecoveryState === "defaulted"
                            ? ShellTheme.errorOutline
                            : ShellTheme.infoOutline
                    }

                    Label {
                        anchors.fill: parent
                        text: root.coreRecoveryMessage
                        color: root.coreRecoveryState === "defaulted"
                            ? ShellTheme.errorContainerForeground
                            : ShellTheme.infoContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                }

                Frame {
                    id: componentRecoveryWarning

                    objectName: "componentRecoveryWarning"
                    Layout.fillWidth: true
                    visible: root.componentRecoveryWarningVisible
                    padding: 16

                    background: Rectangle {
                        color: root.componentRecoveryState === "defaulted"
                            ? ShellTheme.errorContainer
                            : ShellTheme.infoContainer
                        radius: 12
                        border.color:
                            root.componentRecoveryState === "defaulted"
                                ? ShellTheme.errorOutline
                                : ShellTheme.infoOutline
                    }

                    Label {
                        anchors.fill: parent
                        text: root.componentRecoveryMessage
                        color: root.componentRecoveryState === "defaulted"
                            ? ShellTheme.errorContainerForeground
                            : ShellTheme.infoContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                }

                Frame {
                    id: coreConfigurationError

                    objectName: "coreConfigurationError"
                    Layout.fillWidth: true
                    visible: root.coreConfigurationErrorVisible
                    padding: 16

                    background: Rectangle {
                        color: ShellTheme.errorContainer
                        radius: 12
                        border.color: ShellTheme.errorOutline
                    }

                    Label {
                        objectName: "coreConfigurationErrorLabel"
                        anchors.fill: parent
                        text: qsTr("The Bar settings could not be saved. %1").arg(
                            root.coreErrorText
                        )
                        color: ShellTheme.errorContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                }

                Frame {
                    id: componentConfigurationError

                    objectName: "componentConfigurationError"
                    Layout.fillWidth: true
                    visible: root.componentConfigurationErrorVisible
                    padding: 16

                    background: Rectangle {
                        color: ShellTheme.errorContainer
                        radius: 12
                        border.color: ShellTheme.errorOutline
                    }

                    Label {
                        objectName: "componentConfigurationErrorLabel"
                        anchors.fill: parent
                        text: qsTr("The widget settings could not be saved. %1").arg(
                            root.componentErrorText
                        )
                        color: ShellTheme.errorContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                }

                Frame {
                    Layout.fillWidth: true
                    padding: SettingsMetrics.sectionPadding

                    background: SettingsSectionBackground {}

                    contentItem: ColumnLayout {
                        spacing: 10

                        Label {
                            id: outputHeading
                            text: qsTr("Standalone bar display")
                            font.pixelSize: SettingsMetrics.headingSize
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.coreServiceAvailable && !root.standaloneBarOutputSupported
                                ? qsTr("Update the configuration service to choose a bar display.")
                                : qsTr("Choose where the bar appears on displays without a connected frame.")
                            color: root.palette.placeholderText
                            wrapMode: Text.Wrap
                        }

                        DisplayOutputPicker {
                            id: barOutputPicker
                            Layout.fillWidth: true
                            pickerName: "standaloneBarOutput"
                            resetName: "resetStandaloneBarOutput"
                            label: outputHeading.text
                            resetLabel: qsTr("Reset standalone bar to all displays")
                            savedOutput: root.standaloneBarOutput
                            enabled: root.coreControlsEnabled && root.standaloneBarOutputSupported
                            onOutputRequested: output => root.standaloneBarOutputRequested(output)
                        }
                        PlacementChoice {
                            id: standaloneBarPlacement
                            Layout.fillWidth: true
                            title: qsTr("Standalone bar edge")
                            pickerName: "standaloneBarEdgePicker"
                            resetName: "resetStandaloneBarEdge"
                            resetLabel: qsTr("Reset standalone bar edge")
                            defaultValue: "top"
                            savedValue: root.standaloneBarEdge
                            writable: root.coreControlsEnabled && root.standaloneBarEdgeSupported
                            conflicts: root.standaloneBarConflicts
                            description: root.coreServiceAvailable && !root.standaloneBarEdgeSupported
                                ? qsTr("Update the configuration service to choose a bar edge.") : ""
                            onValueRequested: value => root.standaloneBarEdgeRequested(value)
                        }
                        PlacementChoice {
                            Layout.fillWidth: true
                            title: qsTr("Standalone bar visibility")
                            pickerName: "standaloneBarVisibilityPicker"
                            resetName: "resetStandaloneBarVisibility"
                            resetLabel: qsTr("Reset standalone bar visibility")
                            choices: ["always", "auto-hide", "dodge"]
                            labels: ({"always": qsTr("Always visible"), "auto-hide": qsTr("Auto-hide"),
                                "dodge": qsTr("Hide on overlap")})
                            conflicts: root.standaloneBarVisibilityModeSupported ? ({})
                                : ({"dodge": qsTr("Update the configuration service to use this mode.")})
                            defaultValue: "always"
                            savedValue: root.standaloneBarVisibilityMode
                            writable: root.coreControlsEnabled && root.barVisibilitySupported
                            description: {
                                if (root.coreServiceAvailable && !root.barVisibilitySupported)
                                    return qsTr("Update the configuration service to change bar visibility.");
                                if (savedValue === "dodge")
                                    return qsTr("Hide when a window overlaps this bar. Move to the edge to reveal it. A maximized window keeps the bar attached.");
                                if (savedValue === "auto-hide")
                                    return qsTr("Move to the edge to reveal the bar. It stays visible with an open panel or a maximized window.");
                                return qsTr("Reserve space for the standalone bar.");
                            }
                            errorText: root.standaloneBarVisibilityModeError
                            onValueRequested: value => root.standaloneBarVisibilityModeRequested(value)
                        }
                    }
                }

                BarWidgetOrderCard {
                    id: widgetOrderCard
                    Layout.fillWidth: true
                    order: root.widgetOrder
                    onConfigureTimeRequested: instanceId => clockEditor.edit(instanceId)
                    onBluetoothSettingsRequested: root.bluetoothSettingsRequested()
                    onKeyboardProfilesRequested: root.keyboardProfilesRequested()
                    onConfigureDeviceRequested: (instanceId, factory) => {
                        if (factory === "power") {
                            root.powerSettingsRequested(instanceId);
                            return;
                        }
                        if (factory === "network") {
                            networkEditor.edit(instanceId);
                            return;
                        }
                        if (factory === "privacy-indicator") {
                            privacyEditor.edit(instanceId);
                            return;
                        }
                        deviceEditor.factory = factory;
                        deviceEditor.edit(instanceId);
                    }
                    onConfigureTrayRequested: root.revealTray()
                    writable: root.componentWritable && !root.componentBusy
                    onDuplicateWidgetRequested: instanceId => {
                        const next = WidgetOrder.duplicateWidget(root.widgetSnapshot, root.widgetOrder, instanceId,
                                                                  TimeWidgetSettings.newInstanceId());
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                    onRemoveWidgetRequested: instanceId => {
                        const next = WidgetOrder.removeWidget(root.widgetSnapshot, root.widgetOrder, instanceId);
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                    onSplitClockRequested: instanceId => {
                        const next = WidgetOrder.splitClock(root.widgetSnapshot, root.widgetOrder, instanceId, TimeWidgetSettings.newInstanceId());
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                    onCombineClocksRequested: (anchorId, peerId) => {
                        const next = WidgetOrder.combineClocks(root.widgetSnapshot, root.widgetOrder, anchorId, peerId);
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                    onClockVisibilityRequested: (instanceId, visible) => {
                        const next = WidgetOrder.setClockVisible(root.widgetSnapshot, root.widgetOrder, instanceId, visible);
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                    onMoveRequested: (region, instanceId, step) => {
                        const next = WidgetOrder.moved(root.widgetSnapshot, root.widgetOrder, region, instanceId, step);
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                    onTransferRequested: (source, instanceId, destination) => {
                        const next = WidgetOrder.transferred(root.widgetSnapshot, root.widgetOrder, source, instanceId, destination);
                        if (next)
                            root.widgetOrderSaveRequested(next);
                    }
                }

                Frame {
                    objectName: "barPlacementSettingsCard"
                    Layout.fillWidth: true
                    padding: SettingsMetrics.sectionPadding

                    background: SettingsSectionBackground {}

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: 10

                        Label {
                            text: qsTr("Placement")
                            color: root.palette.text
                            font.pixelSize: SettingsMetrics.headingSize
                            font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.coreServiceAvailable && !root.barAttachmentModeSupported
                                ? qsTr("Update the configuration service to change bar attachment.")
                                : qsTr("Automatic attaches the bar when a window is maximized on its display. Always attached keeps it against its chosen edge.")
                            color: root.palette.placeholderText
                            font.pixelSize: 13
                            wrapMode: Text.Wrap
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            ShellComboBox {
                                id: attachmentControl

                                objectName: "barAttachmentMode"
                                Layout.preferredWidth: Math.max(160, implicitWidth)
                                implicitContentWidthPolicy: ComboBox.WidestTextWhenCompleted
                                implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
                                model: [qsTr("Automatic"), qsTr("Always attached")]
                                enabled: root.coreControlsEnabled && root.barAttachmentModeSupported
                                Accessible.name: qsTr("Bar attachment")

                                onActivated: index => root.barAttachmentModeRequested(
                                    index === 1 ? "always-attached" : "automatic"
                                )

                                Binding on currentIndex {
                                    value: root.barAttachmentMode === "always-attached" ? 1 : 0
                                    when: !root.coreBusy
                                    restoreMode: Binding.RestoreNone
                                }
                            }

                            Item { Layout.fillWidth: true }

                            ShellButton {
                                objectName: "resetBarAttachmentMode"
                                implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
                                text: qsTr("Reset")
                                enabled: attachmentControl.enabled && root.barAttachmentMode !== "automatic"
                                Accessible.name: qsTr("Reset bar placement")

                                onClicked: root.resetBarAttachmentModeRequested()
                            }
                        }
                    }
                }

                Frame {
                    Layout.fillWidth: true
                    padding: SettingsMetrics.sectionPadding

                    background: SettingsSectionBackground {}

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: SettingsMetrics.rowGap

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            Label {
                                text: qsTr("Size")
                                color: root.palette.text
                                font.pixelSize: SettingsMetrics.headingSize
                                font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                                Accessible.name: text
                            }

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Changes are previewed immediately and saved when you release the control.")
                                color: root.palette.placeholderText
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                            }
                        }

                        BarHeightControl {
                            id: heightControl

                            objectName: "barHeightControl"
                            Layout.fillWidth: true
                            value: root.barHeight
                            minimumValue: root.minimumBarHeight
                            maximumValue: root.maximumBarHeight
                            defaultValue: root.defaultBarHeight
                            busy: !root.coreControlsEnabled
                            enabled: root.coreControlsEnabled

                            onValueRequested: value => root.barHeightRequested(value)
                            onResetRequested: root.resetBarHeightRequested()
                        }

                        Label {
                            Layout.fillWidth: true
                            text: qsTr("Changes are saved automatically and applied to every bar.")
                            color: root.palette.placeholderText
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                    }
                }

                Frame {
                    objectName: "sharedSpacingSettingsCard"
                    Layout.fillWidth: true
                    padding: SettingsMetrics.sectionPadding

                    background: SettingsSectionBackground {}

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: SettingsMetrics.rowGap

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            Label {
                                text: qsTr("Spacing")
                                color: root.palette.text
                                font.pixelSize: SettingsMetrics.headingSize
                                font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                                Accessible.name: text
                            }

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Set the space within the desktop frame and around its outer edges.")
                                color: root.palette.placeholderText
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: root.width < 720 ? 1 : 2
                            columnSpacing: 22
                            rowSpacing: 14

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Inner spacing")
                                        color: root.palette.text
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Space between the floating bar and windows.")
                                        color: root.palette.placeholderText
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                        textFormat: Text.PlainText
                                    }
                                }

                                ShellSpinBox {
                                    objectName: "shellInnerSpacing"
                                    Layout.preferredWidth: 104
                                    implicitHeight: Math.max(
                                        44,
                                        implicitBackgroundHeight,
                                        implicitContentHeight + topPadding + bottomPadding
                                    )
                                    from: 0
                                    to: 32
                                    value: root.spacingDraftInner
                                    editable: false
                                    enabled: root.coreControlsEnabled
                                    Accessible.name: qsTr("Shared inner spacing")

                                    onValueModified: root.requestSharedSpacing(
                                        value,
                                        root.spacingDraftOuter,
                                        root.spacingDraftSync
                                    )
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Outer spacing")
                                        color: root.palette.text
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Space between the floating bar, windows, and monitor edges.")
                                        color: root.palette.placeholderText
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                        textFormat: Text.PlainText
                                    }
                                }

                                ShellSpinBox {
                                    objectName: "shellOuterSpacing"
                                    Layout.preferredWidth: 104
                                    implicitHeight: Math.max(
                                        44,
                                        implicitBackgroundHeight,
                                        implicitContentHeight + topPadding + bottomPadding
                                    )
                                    from: 0
                                    to: 32
                                    value: root.spacingDraftOuter
                                    editable: false
                                    enabled: root.coreControlsEnabled
                                    Accessible.name: qsTr("Shared outer spacing")

                                    onValueModified: root.requestSharedSpacing(
                                        root.spacingDraftInner,
                                        value,
                                        root.spacingDraftSync
                                    )
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Sync Hyprland window spacing")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                }

                                Label {
                                    objectName: "sharedSpacingAuthorityMessage"
                                    Layout.fillWidth: true
                                    text: root.spacingDraftSync
                                        ? qsTr("HyprShelld controls Hyprland's normal inner and outer window gaps. The matching Hyprland options remain read-only while synchronization is on.")
                                        : qsTr("Hyprland can use its own normal window gaps without changing the HyprShelld bar. The bar still attaches to a covering maximized window; gapless geometry applies once the protected maximize rule has been safely applied.")
                                    color: root.palette.placeholderText
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                }
                            }

                            ShellCheckBox {
                                objectName: "syncHyprlandWindowSpacing"
                                implicitHeight: Math.max(
                                    44,
                                    implicitBackgroundHeight,
                                    implicitContentHeight + topPadding + bottomPadding
                                )
                                checked: root.spacingDraftSync
                                enabled: root.coreControlsEnabled
                                text: qsTr("Sync")
                                Accessible.name: qsTr("Sync Hyprland window spacing with HyprShelld")

                                onClicked: root.requestSharedSpacing(
                                    root.spacingDraftInner,
                                    root.spacingDraftOuter,
                                    checked
                                )
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("These margins apply when the bar floats. An attached bar sits flush with the top edge.")
                                color: root.palette.placeholderText
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                            }

                            ShellButton {
                                objectName: "resetSharedSpacing"
                                implicitHeight: Math.max(
                                    44,
                                    implicitBackgroundHeight,
                                    implicitContentHeight + topPadding + bottomPadding
                                )
                                text: qsTr("Reset")
                                enabled: root.coreControlsEnabled
                                    && root.spacingDraftDirty
                                Accessible.name: qsTr("Reset shared spacing settings")

                                onClicked: root.resetSharedSpacing()
                            }
                        }
                    }
                }

                Frame {
                    id: sharedBorderSettingsCard

                    objectName: "sharedBorderSettingsCard"
                    Layout.fillWidth: true
                    padding: SettingsMetrics.sectionPadding

                    background: SettingsSectionBackground {}

                    ColumnLayout {
                        anchors.fill: parent
                        spacing: SettingsMetrics.rowGap

                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 3

                            Label {
                                text: qsTr("Shared shell border")
                                color: root.palette.text
                                font.pixelSize: SettingsMetrics.headingSize
                                font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                                Accessible.name: text
                            }

                            Label {
                                objectName: "sharedBorderSummary"
                                Layout.fillWidth: true
                                text: qsTr("Use one HyprShelld border stroke for the Bar and Launcher. Its color follows the shell theme, and synchronized Hyprland windows use the shared geometry.")
                                color: root.palette.placeholderText
                                font.pixelSize: 13
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Show border")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                }

                                Label {
                                    objectName: "shellBorderEnabledDescription"
                                    Layout.fillWidth: true
                                    text: qsTr("Show the shared border line on the Bar and Launcher and, while synced, on Hyprland windows. Width and radius are kept when hidden.")
                                    color: root.palette.placeholderText
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                }
                            }

                            ShellSwitch {
                                id: shellBorderEnabledControl

                                objectName: "shellBorderEnabled"
                                implicitHeight: Math.max(
                                    44,
                                    implicitBackgroundHeight,
                                    implicitContentHeight + topPadding + bottomPadding
                                )
                                checked: root.borderDraftEnabled
                                enabled: root.coreControlsEnabled
                                text: checked ? qsTr("On") : qsTr("Off")
                                Accessible.name: qsTr("Show shared border on the Bar, Launcher, and synchronized windows")

                                onClicked: root.requestSharedBorder(
                                    checked,
                                    root.borderDraftWidth,
                                    root.borderDraftRadius,
                                    root.borderDraftSync
                                )
                            }
                        }

                        GridLayout {
                            Layout.fillWidth: true
                            columns: root.width < 720 ? 1 : 2
                            columnSpacing: 22
                            rowSpacing: 14

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Border width")
                                        color: root.palette.text
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                    }

                                    Label {
                                        objectName: "shellBorderWidthDescription"
                                        Layout.fillWidth: true
                                        text: qsTr("Thickness in logical pixels. Launcher keeps its content padding as the border grows.")
                                        color: root.palette.placeholderText
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }

                                ShellSpinBox {
                                    id: shellBorderWidthControl

                                    objectName: "shellBorderWidth"
                                    Layout.preferredWidth: 104
                                    implicitHeight: Math.max(
                                        44,
                                        implicitBackgroundHeight,
                                        implicitContentHeight + topPadding + bottomPadding
                                    )
                                    from: 0
                                    to: 20
                                    value: root.borderDraftWidth
                                    editable: false
                                    enabled: root.coreControlsEnabled
                                    Accessible.name: qsTr("Shared border width")

                                    onValueModified: root.requestSharedBorder(
                                        root.borderDraftEnabled,
                                        value,
                                        root.borderDraftRadius,
                                        root.borderDraftSync
                                    )
                                }
                            }

                            RowLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 12

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Corner radius")
                                        color: root.palette.text
                                        font.pixelSize: 14
                                        font.weight: Font.Medium
                                    }

                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("Round the bar and synchronized window corners.")
                                        color: root.palette.placeholderText
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }

                                ShellSpinBox {
                                    id: shellBorderRadiusControl

                                    objectName: "shellBorderRadius"
                                    Layout.preferredWidth: 104
                                    implicitHeight: Math.max(
                                        44,
                                        implicitBackgroundHeight,
                                        implicitContentHeight + topPadding + bottomPadding
                                    )
                                    from: 0
                                    to: 20
                                    value: root.borderDraftRadius
                                    editable: false
                                    enabled: root.coreControlsEnabled
                                    Accessible.name: qsTr("Shared corner radius")

                                    onValueModified: root.requestSharedBorder(
                                        root.borderDraftEnabled,
                                        root.borderDraftWidth,
                                        value,
                                        root.borderDraftSync
                                    )
                                }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 16

                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                spacing: 2

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Sync Hyprland window borders")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: Font.Medium
                                }

                                Label {
                                    objectName: "sharedBorderAuthorityMessage"
                                    Layout.fillWidth: true
                                    text: root.borderDraftSync
                                        ? qsTr("HyprShelld controls Hyprland's window border width and corner radius. The matching Hyprland options remain read-only while synchronization is on.")
                                        : qsTr("Hyprland can use its own window border override without changing the HyprShelld bar.")
                                    color: root.palette.placeholderText
                                    font.pixelSize: 12
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                }
                            }

                            ShellCheckBox {
                                id: syncHyprlandWindowBordersControl

                                objectName: "syncHyprlandWindowBorders"
                                implicitHeight: Math.max(
                                    44,
                                    implicitBackgroundHeight,
                                    implicitContentHeight + topPadding + bottomPadding
                                )
                                checked: root.borderDraftSync
                                enabled: root.coreControlsEnabled
                                text: qsTr("Sync")
                                Accessible.name: qsTr("Sync Hyprland window borders with HyprShelld")

                                onClicked: root.requestSharedBorder(
                                    root.borderDraftEnabled,
                                    root.borderDraftWidth,
                                    root.borderDraftRadius,
                                    checked
                                )
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 12

                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Each change is saved as one shared border update.")
                                color: root.palette.placeholderText
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }

                            ShellButton {
                                objectName: "resetSharedBorder"
                                implicitHeight: Math.max(
                                    44,
                                    implicitBackgroundHeight,
                                    implicitContentHeight + topPadding + bottomPadding
                                )
                                text: qsTr("Reset")
                                enabled: root.coreControlsEnabled
                                    && root.borderDraftDirty
                                Accessible.name: qsTr("Reset shared border settings")

                                onClicked: root.resetSharedBorder()
                            }
                        }
                    }
                }

                SystemTraySettings {
                    id: traySettings
                    Layout.fillWidth: true
                    preferences: root.trayPreferences
                    widgetOrder: root.widgetOrder
                    supported: root.trayPreferencesSupported
                    serviceAvailable: root.coreServiceAvailable
                    busy: root.coreBusy || root.componentBusy
                    errorText: root.trayErrorText
                    onAppearanceRequested: (limit, spacing, expansion, tint, strength) =>
                        root.trayAppearanceRequested(limit, spacing, expansion, tint, strength)
                    onOrganizationRequested: (order, hidden, expectedOrder, expectedHidden) =>
                        root.trayOrganizationRequested(order, hidden, expectedOrder, expectedHidden)
                    onResetRequested: root.trayResetRequested()
                    onKeyboardFocusRequested: control => {
                        const viewport = barOptionsScrollView.contentItem as Flickable;
                        if (!viewport)
                            return;
                        const top = control.mapToItem(viewport.contentItem, 0, 0).y;
                        if (top < viewport.contentY)
                            viewport.contentY = top;
                        else if (top + control.height > viewport.contentY + viewport.height)
                            viewport.contentY = top + control.height - viewport.height;
                    }
                }

                WorkspaceSwitcherSettings {
                    objectName: "workspaceSwitcherSettingsCard"
                    Layout.fillWidth: true
                    showIdentifiers: root.workspaceShowIdentifiers
                    showNames: root.workspaceShowNames
                    showApplications: root.workspaceShowApplications
                    maximumApplications: root.workspaceMaximumApplications
                    occupiedOnly: root.workspaceOccupiedOnly
                    scrollMode: root.workspaceScrollMode
                    controlsEnabled: root.workspaceControlsEnabled
                    featureAvailable: root.workspaceFeatureAvailable
                    featureEnabled: root.workspaceFeatureEnabled
                    synchronizationBusy: root.componentBusy
                    synchronizationError: root.componentErrorText

                    onWorkspaceSwitcherRequested: (
                        showIdentifiers,
                        showNames,
                        showApplications,
                        maximumApplications,
                        occupiedOnly,
                        scrollMode
                    ) => root.workspaceSwitcherRequested(
                        showIdentifiers,
                        showNames,
                        showApplications,
                        maximumApplications,
                        occupiedOnly,
                        scrollMode
                    )
                    onResetRequested: root.resetWorkspaceSwitcherRequested()
                }

                Item {
                    Layout.preferredHeight: 12
                }
            }
        }
    }
}
