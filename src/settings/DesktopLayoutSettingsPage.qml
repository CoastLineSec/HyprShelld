pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    property var desktop: null

    readonly property var editingRail: railEditor.previewing ? railEditor.previewValue : undefined
    readonly property var editingRadius: radiusEditor.previewing ? radiusEditor.previewValue : undefined
    readonly property var editingDockSize: iconSizeEditor.previewing ? iconSizeEditor.previewValue : undefined
    readonly property var editingDockSpacing: spacingEditor.previewing ? spacingEditor.previewValue : undefined
    required property bool framePage
    property string standaloneDockOutput: ""
    property string standaloneDockEdge: "bottom"
    property bool standaloneDockEdgeSupported: false
    property string standaloneDockEdgeError: ""
    signal standaloneDockEdgeRequested(string edge)
    property bool fourEdgesSupported: false
    property string standaloneBarEdge: "top"
    property string connectedFrameBarEdge: "top"
    property string connectedFrameDockEdge: "bottom"
    property string dockVisibilityMode: "always"
    property bool connectedFrameBarEdgeSupported: false
    property bool connectedFrameDockEdgeSupported: false
    property bool dockVisibilityModeSupported: false
    property string connectedFrameBarEdgeError: ""
    property string connectedFrameDockEdgeError: ""
    property string dockVisibilityModeError: ""
    property var standaloneDockConflicts: ({})
    property var frameBarConflicts: ({})
    property var frameDockConflicts: ({})
    readonly property string barConflict: framePage
        ? frameDockConflicts[connectedFrameBarEdge] || ""
        : standaloneDockConflicts[standaloneBarEdge] || ""
    signal barPlacementRequested()
    signal connectedFrameBarEdgeRequested(string edge)
    signal connectedFrameDockEdgeRequested(string edge)
    signal dockVisibilityModeRequested(string value)
    property int barInnerSpacing: 8
    property string standaloneBarOutput: ""
    property string connectedFrameOutput: ""
    property bool connectedFrameOutputSupported: false
    property string connectedFrameOutputError: ""
    readonly property bool frameOnPreview: FrameGeometry.appliesToOutput(
        connectedFrameEnabled, connectedFrameOutput, previewOutputName)
    signal connectedFrameOutputRequested(string output)
    property bool standaloneDockOutputSupported: false
    property string standaloneDockOutputError: ""
    property string previewOutputName: Screen.name
    property alias connectedOutputNames: dockOutputPicker.connectedOutputNames
    signal standaloneDockOutputRequested(string output)
    required property bool dockEnabled
    required property bool connectedFrameEnabled
    required property int railThickness
    required property int minimumRailThickness
    required property int maximumRailThickness
    required property int defaultRailThickness
    required property bool railThicknessSupported
    property string railThicknessError: ""
    required property int innerRadius
    required property int minimumInnerRadius
    required property int maximumInnerRadius
    required property int defaultInnerRadius
    required property bool innerRadiusSupported
    property string innerRadiusError: ""
    required property int dockIconSize
    required property int minimumDockIconSize
    required property int maximumDockIconSize
    required property int defaultDockIconSize
    required property bool dockIconSizeSupported
    property string dockIconSizeError: ""
    signal dockIconSizeRequested(int size)
    signal dockIconSizeResetRequested()
    required property int dockItemSpacing
    required property int minimumDockItemSpacing
    required property int maximumDockItemSpacing
    required property int defaultDockItemSpacing
    required property bool dockItemSpacingSupported
    property string dockItemSpacingError: ""
    signal dockItemSpacingRequested(int spacing)
    signal dockItemSpacingResetRequested()
    property var dockPins: []
    property bool dockPinsSupported: false
    property bool dockPinReorderSupported: false
    property int maximumDockPins: 2
    readonly property var pinnedIds: new Set(dockPins.map(pin => pin.desktopId))
    property string restorePinFocus: ""
    property int restoreMoveStep: 0
    signal moveFocusRequested(string desktopId, int step)
    function restoreMoveFocus() {
        if (!restorePinFocus || busy)
            return;
        moveFocusRequested(restorePinFocus, restoreMoveStep);
        restorePinFocus = "";
    }
    onDockPinsChanged: Qt.callLater(restoreMoveFocus)
    onBusyChanged: { if (!busy) Qt.callLater(restoreMoveFocus); }
    onVisibleChanged: { if (!visible) restorePinFocus = ""; }
    property var installedApps: ({})
    property string catalogStatus: "unavailable"
    property bool catalogComplete: false
    property string pinError: ""
    readonly property bool catalogUsable: catalogStatus === "ready" || catalogStatus === "degraded"
    readonly property var pinChoices: {
        if (framePage || !visible)
            return [];
        const options = Object.values(installedApps)
            .filter(app => app.desktopId !== Application.name + ".desktop")
            .sort((a, b) => a.name.localeCompare(b.name) || a.desktopId.localeCompare(b.desktopId));
        return options.map((app, index) => ({
            id: app.desktopId,
            label: app.name === options[index - 1]?.name || app.name === options[index + 1]?.name
                ? qsTr("%1 (%2)").arg(app.name).arg(app.desktopId) : app.name
        }));
    }
    signal addDockPinRequested(string desktopId)
    signal removeDockPinRequested(string desktopId)
    signal moveDockPinBeforeRequested(string desktopId, string beforeId)
    signal replaceDockPinRequested(string oldId, string newId)
    required property bool dockVisible
    required property bool serviceAvailable
    required property bool preferenceSupported
    required property bool busy
    required property bool barAttached
    required property int barHeight
    required property int outerSpacing
    required property int borderWidth
    required property int cornerRadius
    property string errorText: ""
    property real contentTopMargin: SettingsMetrics.pageTop
    readonly property real viewportHeight: Window.window?.height ?? 480
    readonly property bool controlsEnabled: serviceAvailable && preferenceSupported && !busy
    readonly property bool savedValue: framePage ? connectedFrameEnabled : dockEnabled
    signal preferenceRequested(bool enabled)
    signal resetRequested()
    signal railThicknessRequested(int thickness)
    signal railThicknessResetRequested()
    signal innerRadiusRequested(int radius)
    signal innerRadiusResetRequested()

    objectName: framePage ? "frameSettingsPage" : "dockSettingsPage"
    background: Rectangle { color: ShellTheme.canvas }

    header: Item {
        implicitHeight: headerContents.implicitHeight + headerContents.spacing

        ColumnLayout {
            id: headerContents

            width: Math.min(parent.width, 1028)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: root.viewportHeight < 540 ? 8 : SettingsMetrics.sectionGap

            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: root.viewportHeight < 540 ? Math.min(12, root.contentTopMargin) : root.contentTopMargin
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset

                Label {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    readonly property string title: root.framePage ? qsTr("Frame") : qsTr("Dock")
                    text: root.previewOutputName && ((root.connectedFrameEnabled && root.connectedFrameOutput)
                        || (!root.frameOnPreview && (root.standaloneDockOutput || root.standaloneBarOutput)))
                        ? qsTr("%1 · Preview on %2").arg(title).arg(root.previewOutputName) : title
                    elide: Text.ElideRight
                    color: ShellTheme.onBackground
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                    Accessible.role: Accessible.Heading
                }

                ShellCheckBox {
                    id: maximizePreview
                    objectName: "layoutPreviewMaximized"
                    text: qsTr("Maximized")
                    Accessible.name: qsTr("Preview a maximized window")
                }
            }

            Rectangle {
                id: preview
                objectName: "frameLayoutDesktopPreview"

                Layout.fillWidth: true
                Layout.alignment: Qt.AlignHCenter
                Layout.maximumWidth: root.desktop ? implicitHeight * root.desktop.displayWidth / root.desktop.displayHeight : Infinity
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                implicitHeight: root.viewportHeight < 540 ? Math.max(64, Math.round(root.viewportHeight * 0.22)) : 160
                readonly property real desktopScale: root.desktop
                    ? Math.max(0.01, width / root.desktop.displayWidth) : 0.5
                DesktopBackdrop {
                    anchors.fill: parent
                    visible: !!root.desktop
                    wallpaper: root.desktop?.wallpaper ?? null
                    displayWidth: root.desktop?.displayWidth ?? width
                    displayHeight: root.desktop?.displayHeight ?? height
                    fallback: root.desktop?.colorFor(ShellTheme.effectiveMode, "well") ?? ShellTheme.well
                }
                color: Qt.tint(ShellTheme.well, Qt.rgba(ShellTheme.primary.r,
                    ShellTheme.primary.g, ShellTheme.primary.b, 0.18))
                clip: true
                readonly property bool showBar: root.frameOnPreview || !root.standaloneBarOutput
                    || root.standaloneBarOutput === root.previewOutputName
                readonly property bool showDock: (root.frameOnPreview || !root.standaloneDockOutput
                    || root.standaloneDockOutput === root.previewOutputName)
                    && (root.dockVisible || (!root.framePage && (iconSizeEditor.previewing || spacingEditor.previewing)))
                Accessible.role: Accessible.Graphic
                Accessible.description: root.previewOutputName
                    ? qsTr("Preview for %1").arg(root.previewOutputName) : ""
                readonly property string barEdge: root.frameOnPreview ? root.connectedFrameBarEdge : root.standaloneBarEdge
                Accessible.name: root.frameOnPreview
                    ? (preview.showDock ? qsTr("Desktop preview with the bar and dock joined to the frame")
                                        : qsTr("Desktop preview with the bar joined to the frame"))
                    : preview.showBar ? (preview.showDock ? qsTr("Desktop preview with a bar and a separate dock")
                                                         : qsTr("Desktop preview with the bar only"))
                    : preview.showDock ? qsTr("Desktop preview with the dock only") : qsTr("Desktop preview")

                Rectangle {
                    objectName: "layoutPreviewMaximizedClient"
                    visible: maximizePreview.checked
                    x: previewEdges.leftInset
                    y: previewEdges.topInset
                    width: Math.max(0, parent.width - x - previewEdges.rightInset)
                    height: Math.max(0, parent.height - y - previewEdges.bottomInset)
                    color: root.desktop?.colorFor(ShellTheme.effectiveMode, "card") ?? ShellTheme.card
                    border.color: root.desktop?.primary ?? ShellTheme.shellBorder
                    border.width: (root.desktop?.borderWidth ?? 1) * preview.desktopScale
                    opacity: root.desktop?.opacityActive ?? 1
                }

                DesktopBarContent {
                    id: previewBar
                    desktop: root.desktop
                    objectName: "layoutPreviewBar"
                    visible: preview.showBar
                    readonly property real inset: attachedToTopEdge ? 0 : root.outerSpacing * preview.desktopScale
                    edge: preview.barEdge
                    readonly property bool verticalBar: FrameGeometry.vertical(edge)
                    x: edge === "right" ? preview.width - width * scale - inset : inset
                    y: edge === "bottom" ? preview.height - height * scale - inset : inset
                    width: verticalBar ? implicitHeight : Math.max(0, preview.width - 2 * inset) / preview.desktopScale
                    height: verticalBar ? Math.max(0, preview.height - 2 * inset) / preview.desktopScale : implicitHeight
                    scale: preview.desktopScale
                    transformOrigin: Item.TopLeft
                    barHeight: root.barHeight
                    shellBorderEnabled: root.borderWidth > 0
                    shellBorderWidth: root.borderWidth
                    shellBorderRadius: root.cornerRadius
                    connectedFrameEnabled: root.frameOnPreview
                    maximized: maximizePreview.checked
                    attachedToTopEdge: connectedFrameEnabled || root.barAttached || maximized
                    configurationAvailable: root.serviceAvailable
                    screenName: root.previewOutputName
                    animationsEnabled: false
                    Accessible.ignored: true
                }

                DesktopEdgesPreview {
                    id: previewEdges
                    desktop: root.desktop
                    anchors.fill: parent
                    maximized: maximizePreview.checked
                    windowOverlaps: maximizePreview.checked
                    connectedFrame: root.frameOnPreview
                    railThickness: root.framePage ? railEditor.previewValue : root.railThickness
                    innerRadius: root.framePage ? radiusEditor.previewValue : root.innerRadius
                    dockVisible: preview.showDock
                    dockIconSize: root.framePage ? root.dockIconSize : iconSizeEditor.previewValue
                    dockItemSpacing: root.framePage ? root.dockItemSpacing : spacingEditor.previewValue
                    dockEdge: root.frameOnPreview ? root.connectedFrameDockEdge : root.standaloneDockEdge
                    barEdge: preview.barEdge
                    visibilityMode: root.dockVisibilityMode
                    barReservation: preview.showBar ? previewBar.inset + previewBar.implicitHeight * preview.desktopScale
                        + (previewBar.attachedToTopEdge ? 0 : root.barInnerSpacing * preview.desktopScale) : 0
                    dockPins: root.dockPins
                    desktopScale: preview.desktopScale
                    renderedBarHeight: preview.showBar ? previewBar.implicitHeight : 0
                    borderWidth: root.borderWidth
                    cornerRadius: root.cornerRadius
                }
            }
        }
    }

    SettingsScrollView {
        id: scroll
        objectName: "frameLayoutOptionsScroll"

        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        function revealControl(control: Item) {
            const viewport = contentItem as Flickable;
            if (!viewport)
                return;
            const top = control.mapToItem(viewport.contentItem, 0, 0).y;
            if (top < viewport.contentY)
                viewport.contentY = top;
            else if (top + control.height > viewport.contentY + viewport.height)
                viewport.contentY = top + control.height - viewport.height;
        }

        ColumnLayout {
            width: Math.min(scroll.availableWidth, 1028)
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap

            Frame {
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        ShellSwitch {
                            id: toggle
                            objectName: root.framePage ? "connectedFrameSwitch" : "showDockSwitch"
                            onVisualFocusChanged: { if (visualFocus) scroll.revealControl(toggle); }
                            Layout.fillWidth: true
                            implicitHeight: 44
                            text: root.framePage ? qsTr("Connected frame") : qsTr("Show dock")
                            checked: root.savedValue
                            enabled: root.controlsEnabled
                            onClicked: {
                                root.preferenceRequested(checked);
                                checked = Qt.binding(() => root.savedValue);
                            }
                        }

                        ShellButton {
                            id: resetToggle
                            objectName: root.framePage ? "resetConnectedFrame" : "resetDockEnabled"
                            onVisualFocusChanged: { if (visualFocus) scroll.revealControl(resetToggle); }
                            implicitHeight: 44
                            text: qsTr("Reset")
                            enabled: root.controlsEnabled && root.savedValue
                            Accessible.name: root.framePage ? qsTr("Reset connected frame") : qsTr("Reset dock visibility")
                            onClicked: root.resetRequested()
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        color: root.serviceAvailable && root.preferenceSupported
                            ? ShellTheme.onSurfaceMuted : ShellTheme.warning
                        text: !root.serviceAvailable
                            ? qsTr("Preferences are unavailable while the configuration service is offline.")
                            : !root.preferenceSupported
                                ? qsTr("Update the configuration service to change this preference.")
                                : root.framePage ? qsTr("Join the bar and any visible dock around the selected displays.")
                                                 : qsTr("Show the dock on its selected displays.")
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: root.errorText.length > 0
                        text: root.errorText
                        textFormat: Text.PlainText
                        color: ShellTheme.error
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                    }

                    Label {
                        id: outputLabel
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        text: root.framePage ? qsTr("Connected frame display") : qsTr("Standalone dock display")
                        color: ShellTheme.onSurface
                        Accessible.role: Accessible.Heading
                    }
                    DisplayOutputPicker {
                        id: dockOutputPicker
                        visible: !root.framePage
                        Layout.fillWidth: true
                        pickerName: "standaloneDockOutputPicker"
                        resetName: "resetStandaloneDockOutput"
                        label: outputLabel.text
                        resetLabel: qsTr("Reset standalone dock to all displays")
                        savedOutput: root.standaloneDockOutput
                        enabled: root.serviceAvailable && root.standaloneDockOutputSupported && !root.busy
                        onOutputRequested: output => root.standaloneDockOutputRequested(output)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }
                    DisplayOutputPicker {
                        visible: root.framePage
                        Layout.fillWidth: true
                        pickerName: "connectedFrameOutputPicker"
                        resetName: "resetConnectedFrameOutput"
                        label: outputLabel.text
                        resetLabel: qsTr("Reset connected frame to all displays")
                        savedOutput: root.connectedFrameOutput
                        connectedOutputNames: root.connectedOutputNames
                        enabled: root.serviceAvailable && root.connectedFrameOutputSupported && !root.busy
                        onOutputRequested: output => root.connectedFrameOutputRequested(output)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }
                    Label {
                        Layout.fillWidth: true
                        text: root.framePage
                            ? (root.serviceAvailable && !root.connectedFrameOutputSupported
                                ? qsTr("Update the configuration service to choose a frame display.")
                                : qsTr("Other displays use their standalone bar and dock settings."))
                            : (root.serviceAvailable && !root.standaloneDockOutputSupported
                                ? qsTr("Update the configuration service to choose a dock display.")
                                : qsTr("Choose where the dock appears on displays without a connected frame."))
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                    }
                    Label {
                        visible: text.length > 0
                        Layout.fillWidth: true
                        text: root.framePage ? root.connectedFrameOutputError : root.standaloneDockOutputError
                        textFormat: Text.PlainText
                        color: ShellTheme.error
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                    }

                    PlacementChoice {
                        Layout.fillWidth: true
                        visible: !root.framePage
                        title: qsTr("Standalone dock edge")
                        pickerName: "standaloneDockEdgePicker"
                        resetName: "resetStandaloneDockEdge"
                        resetLabel: qsTr("Reset standalone dock edge")
                        defaultValue: "bottom"
                        savedValue: root.standaloneDockEdge
                        writable: root.serviceAvailable && root.standaloneDockEdgeSupported && !root.busy
                        choices: root.fourEdgesSupported ? ["top", "bottom", "left", "right"] : ["bottom", "left"]
                        conflicts: root.standaloneDockConflicts
                        description: root.serviceAvailable && !root.standaloneDockEdgeSupported
                            ? qsTr("Update the configuration service to choose a dock edge.")
                            : qsTr("Choose the dock position on displays without a connected frame.")
                        errorText: root.standaloneDockEdgeError
                        onValueRequested: value => root.standaloneDockEdgeRequested(value)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }
                    PlacementChoice {
                        id: frameBarPlacement
                        Layout.fillWidth: true
                        visible: root.framePage
                        title: qsTr("Bar edge in frame")
                        pickerName: "connectedFrameBarEdgePicker"
                        resetName: "resetConnectedFrameBarEdge"
                        resetLabel: qsTr("Reset framed bar edge")
                        defaultValue: "top"
                        savedValue: root.connectedFrameBarEdge
                        conflicts: root.frameBarConflicts
                        writable: root.serviceAvailable && root.connectedFrameBarEdgeSupported && !root.busy
                        errorText: root.connectedFrameBarEdgeError
                        onValueRequested: value => root.connectedFrameBarEdgeRequested(value)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }
                    PlacementChoice {
                        Layout.fillWidth: true
                        visible: root.framePage
                        title: qsTr("Dock edge in frame")
                        pickerName: "connectedFrameDockEdgePicker"
                        resetName: "resetConnectedFrameDockEdge"
                        resetLabel: qsTr("Reset framed dock edge")
                        defaultValue: "bottom"
                        savedValue: root.connectedFrameDockEdge
                        conflicts: root.frameDockConflicts
                        writable: root.serviceAvailable && root.connectedFrameDockEdgeSupported && !root.busy
                        description: root.serviceAvailable && !root.connectedFrameDockEdgeSupported
                            ? qsTr("Update the configuration service to choose frame edges.") : ""
                        errorText: root.connectedFrameDockEdgeError
                        onValueRequested: value => root.connectedFrameDockEdgeRequested(value)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: root.barConflict.length > 0
                        text: root.barConflict
                        textFormat: Text.PlainText
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                    ShellButton {
                        objectName: "dockEditBarPlacement"
                        visible: root.barConflict.length > 0
                        text: root.framePage ? qsTr("Bar edge in frame…") : qsTr("Bar placement…")
                        Accessible.description: root.barConflict
                        onClicked: {
                            if (root.framePage)
                                scroll.revealTarget(frameBarPlacement.pickerControl);
                            else
                                root.barPlacementRequested();
                        }
                    }
                    PlacementChoice {
                        Layout.fillWidth: true
                        visible: !root.framePage
                        title: qsTr("Dock visibility")
                        pickerName: "dockVisibilityModePicker"
                        resetName: "resetDockVisibilityMode"
                        resetLabel: qsTr("Reset dock visibility")
                        choices: ["always", "auto-hide", "dodge"]
                        labels: ({"always": qsTr("Always visible"), "auto-hide": qsTr("Auto-hide"),
                            "dodge": qsTr("Hide on overlap")})
                        defaultValue: "always"
                        savedValue: root.dockVisibilityMode
                        writable: root.serviceAvailable && root.dockVisibilityModeSupported && !root.busy
                        description: root.serviceAvailable && !root.dockVisibilityModeSupported
                            ? qsTr("Update the configuration service to change dock visibility.")
                            : root.dockVisibilityMode === "always" ? qsTr("Reserve space for the dock.")
                            : root.dockVisibilityMode === "auto-hide" ? qsTr("Move the pointer to the dock edge to reveal it.")
                            : qsTr("Hide while a window covers the dock. Move the pointer to the dock edge to reveal it.")
                        errorText: root.dockVisibilityModeError
                        onValueRequested: value => root.dockVisibilityModeRequested(value)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }

                    FrameDimensionEditor {
                        id: iconSizeEditor
                        visible: !root.framePage
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        title: qsTr("Icon size")
                        resetLabel: qsTr("Reset dock icon size")
                        sliderName: "dockIconSizeSlider"
                        readoutName: "dockIconSizeValue"
                        resetName: "resetDockIconSize"
                        editable: !root.framePage && root.serviceAvailable && root.dockIconSizeSupported && !root.busy
                        minimumValue: root.minimumDockIconSize
                        maximumValue: root.maximumDockIconSize
                        defaultValue: root.defaultDockIconSize
                        savedValue: root.dockIconSize
                        unavailableText: root.serviceAvailable && !root.dockIconSizeSupported
                            ? qsTr("Update the configuration service to adjust dock icon size.") : ""
                        errorText: root.dockIconSizeError
                        onValueRequested: value => root.dockIconSizeRequested(value)
                        onResetRequested: root.dockIconSizeResetRequested()
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }

                    FrameDimensionEditor {
                        id: spacingEditor
                        visible: !root.framePage
                        Layout.fillWidth: true
                        Layout.topMargin: 8
                        title: qsTr("Spacing between dock items")
                        resetLabel: qsTr("Reset dock item spacing")
                        sliderName: "dockItemSpacingSlider"
                        readoutName: "dockItemSpacingValue"
                        resetName: "resetDockItemSpacing"
                        editable: !root.framePage && root.serviceAvailable && root.dockItemSpacingSupported && !root.busy
                        minimumValue: root.minimumDockItemSpacing
                        maximumValue: root.maximumDockItemSpacing
                        defaultValue: root.defaultDockItemSpacing
                        savedValue: root.dockItemSpacing
                        unavailableText: root.serviceAvailable && !root.dockItemSpacingSupported
                            ? qsTr("Update the configuration service to adjust dock item spacing.") : ""
                        errorText: root.dockItemSpacingError
                        onValueRequested: value => root.dockItemSpacingRequested(value)
                        onResetRequested: root.dockItemSpacingResetRequested()
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: !root.framePage && root.serviceAvailable
                            && root.dockItemSpacingSupported && root.dockPins.length === 0
                        text: qsTr("Pin an app to see the gap between icons in the preview.")
                        color: ShellTheme.onSurfaceMuted
                        wrapMode: Text.Wrap
                    }
                }
            }

            Frame {
                visible: !root.framePage
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                Layout.bottomMargin: 14
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}

                contentItem: ColumnLayout {
                    id: pinList
                    spacing: 8

                    Label {
                        text: qsTr("Pinned applications")
                        color: ShellTheme.onSurface
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }

                    Repeater {
                        model: root.dockPins.length + (root.dockPins.length < root.maximumDockPins ? 1 : 0)

                        GridLayout {
                            id: pinRow

                            required property int index
                            readonly property var pin: root.dockPins[index] ?? null
                            readonly property string desktopId: pin?.desktopId ?? ""
                            readonly property string pinLabel: root.pinChoices.find(app => app.id === desktopId)?.label
                                || pin?.name || desktopId
                            readonly property bool editable: root.serviceAvailable && root.dockPinsSupported && !root.busy
                            readonly property bool reorder: !!pin && root.dockPinReorderSupported && root.dockPins.length > 1
                            readonly property bool compact: reorder && pinList.width < 420
                            columns: compact ? 3 : 4
                            Layout.fillWidth: true
                            Layout.maximumWidth: Infinity

                            Connections {
                                target: root
                                function onMoveFocusRequested(desktopId: string, step: int) {
                                    if (pinRow.desktopId !== desktopId) return;
                                    const preferred = step < 0 ? earlier : later;
                                    const other = step < 0 ? later : earlier;
                                    if (preferred.enabled) preferred.forceActiveFocus(Qt.TabFocusReason);
                                    else if (other.enabled) other.forceActiveFocus(Qt.TabFocusReason);
                                }
                            }

                            onDesktopIdChanged: {
                                if (pinPicker?.popup?.visible)
                                    pinPicker.popup.close();
                            }

                            ShellComboBox {
                                id: pinPicker
                                objectName: pinRow.pin ? "dockPinPicker" + pinRow.index : "dockPinPicker"
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.columnSpan: pinRow.compact ? 3 : (pinRow.reorder ? 1 : pinRow.pin ? 3 : 4)
                                implicitHeight: 44
                                textRole: "label"
                                valueRole: "id"
                                model: root.pinChoices.filter(app => app.id === pinRow.desktopId
                                    || !root.pinnedIds.has(app.id))
                                currentValue: pinRow.desktopId
                                displayText: pinRow.pin ? pinRow.pinLabel : qsTr("Add an application")
                                Accessible.name: pinRow.pin ? qsTr("Change %1").arg(pinRow.pinLabel) : displayText
                                enabled: pinRow.editable && root.catalogUsable && model.some(app => app.id !== pinRow.desktopId)
                                onVisualFocusChanged: { if (visualFocus) scroll.revealControl(pinPicker); }
                                onActivated: index => {
                                    const nextId = valueAt(index);
                                    currentValue = Qt.binding(() => pinRow.desktopId);
                                    if (!enabled || !nextId || nextId === pinRow.desktopId)
                                        return;
                                    if (pinRow.pin)
                                        root.replaceDockPinRequested(pinRow.desktopId, nextId);
                                    else
                                        root.addDockPinRequested(nextId);
                                }
                            }

                            component MovePinButton: ShellButton {
                                required property int step
                                readonly property string neighborId: root.dockPins[pinRow.index + step]?.desktopId ?? ""
                                property string pressedId
                                property string pressedNeighbor
                                visible: pinRow.reorder
                                Layout.fillWidth: pinRow.compact
                                enabled: visible && pinRow.editable && !!neighborId
                                implicitHeight: 44
                                text: step < 0 ? qsTr("Earlier") : qsTr("Later")
                                Accessible.name: step < 0 ? qsTr("Move %1 earlier").arg(pinRow.pinLabel)
                                                         : qsTr("Move %1 later").arg(pinRow.pinLabel)
                                onVisualFocusChanged: { if (visualFocus) scroll.revealControl(this); }
                                onPressed: {
                                    pressedId = pinRow.desktopId;
                                    pressedNeighbor = neighborId;
                                }
                                onClicked: {
                                    if (pressedId !== pinRow.desktopId || pressedNeighbor !== neighborId)
                                        return;
                                    if (visualFocus) {
                                        root.restorePinFocus = pressedId;
                                        root.restoreMoveStep = step;
                                    }
                                    root.moveDockPinBeforeRequested(step < 0 ? pressedId : pressedNeighbor,
                                                                    step < 0 ? pressedNeighbor : pressedId);
                                }
                            }
                            MovePinButton {
                                id: earlier
                                objectName: "dockPinEarlier" + pinRow.index
                                step: -1
                            }
                            MovePinButton {
                                id: later
                                objectName: "dockPinLater" + pinRow.index
                                step: 1
                            }

                            ShellButton {
                                id: unpin
                                objectName: "unpinDockApp" + pinRow.index
                                visible: !!pinRow.pin
                                Layout.fillWidth: pinRow.compact
                                text: qsTr("Unpin")
                                implicitHeight: 44
                                enabled: visible && pinRow.editable
                                Accessible.name: qsTr("Unpin %1").arg(pinRow.pinLabel)
                                onVisualFocusChanged: { if (visualFocus) scroll.revealControl(unpin); }
                                onClicked: root.removeDockPinRequested(pinRow.desktopId)
                            }
                        }
                    }

                    Label {
                        objectName: "dockPinCatalogStatus"
                        Layout.fillWidth: true
                        text: !root.serviceAvailable ? ""
                            : !root.dockPinsSupported ? qsTr("Update the configuration service to edit pinned applications.")
                            : root.catalogStatus === "initializing" || (root.catalogUsable && !root.catalogComplete)
                                ? qsTr("Loading installed applications…")
                            : !root.catalogUsable ? qsTr("The application catalog is unavailable.")
                            : root.dockPins.some(pin => !root.installedApps[pin.desktopId])
                                ? qsTr("A pinned application is missing from the catalog.")
                            : root.dockPins.length < root.maximumDockPins && root.pinChoices.length === root.dockPins.length
                                ? qsTr("No other installed applications are available.") : ""
                        visible: text.length > 0
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: root.pinError.length > 0
                        text: root.pinError
                        textFormat: Text.PlainText
                        color: ShellTheme.error
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                    }
                }
            }

            Frame {
                visible: root.framePage && root.connectedFrameEnabled
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 4

                    FrameDimensionEditor {
                        id: railEditor
                        Layout.fillWidth: true
                        title: qsTr("Rail thickness")
                        resetLabel: qsTr("Reset rail thickness")
                        sliderName: "frameRailThicknessSlider"
                        readoutName: "frameRailThicknessValue"
                        resetName: "resetFrameRailThickness"
                        editable: root.framePage && root.connectedFrameEnabled && root.serviceAvailable
                            && root.railThicknessSupported && !root.busy
                        minimumValue: root.minimumRailThickness
                        maximumValue: root.maximumRailThickness
                        defaultValue: root.defaultRailThickness
                        savedValue: root.railThickness
                        unavailableText: root.serviceAvailable && !root.railThicknessSupported
                            ? qsTr("Update the configuration service to adjust rail thickness.") : ""
                        errorText: root.railThicknessError
                        onValueRequested: value => root.railThicknessRequested(value)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                        onResetRequested: root.railThicknessResetRequested()
                    }

                    FrameDimensionEditor {
                        id: radiusEditor
                        Layout.fillWidth: true
                        Layout.topMargin: 10
                        title: qsTr("Inner corner radius")
                        resetLabel: qsTr("Reset inner corner radius")
                        sliderName: "frameInnerRadiusSlider"
                        readoutName: "frameInnerRadiusValue"
                        resetName: "resetFrameInnerRadius"
                        editable: root.framePage && root.connectedFrameEnabled && root.serviceAvailable
                            && root.innerRadiusSupported && !root.busy
                        minimumValue: root.minimumInnerRadius
                        maximumValue: root.maximumInnerRadius
                        defaultValue: root.defaultInnerRadius
                        savedValue: root.innerRadius
                        unavailableText: root.serviceAvailable && !root.innerRadiusSupported
                            ? qsTr("Update the configuration service to adjust the inner corner radius.") : ""
                        errorText: root.innerRadiusError
                        onValueRequested: value => root.innerRadiusRequested(value)
                        onKeyboardFocusRequested: control => scroll.revealControl(control)
                        onResetRequested: root.innerRadiusResetRequested()
                    }
                }
            }
        }
    }
}
