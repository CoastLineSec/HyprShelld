pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property bool framePage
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
    property var dockPin: null
    property bool dockPinSupported: false
    property var installedApps: ({})
    property string catalogStatus: "unavailable"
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
    signal dockPinRequested(string desktopId)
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
    property real contentTopMargin: 28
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
            spacing: root.height < 540 ? 8 : 14

            Label {
                Layout.topMargin: root.height < 540 ? Math.min(12, root.contentTopMargin) : root.contentTopMargin
                Layout.leftMargin: 24
                text: root.framePage ? qsTr("Frame") : qsTr("Dock")
                color: ShellTheme.onSurface
                font.pixelSize: 28
                font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }

            Rectangle {
                id: preview
                objectName: "frameLayoutDesktopPreview"

                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                implicitHeight: root.height < 540 ? Math.max(64, Math.round(root.height * 0.22)) : 160
                readonly property real desktopScale: 0.5
                color: Qt.tint(ShellTheme.well, Qt.rgba(ShellTheme.primary.r,
                    ShellTheme.primary.g, ShellTheme.primary.b, 0.18))
                clip: true
                Accessible.role: Accessible.Graphic
                Accessible.name: root.connectedFrameEnabled
                    ? (root.dockVisible ? qsTr("Desktop preview with the bar and dock joined to the frame")
                                        : qsTr("Desktop preview with the bar joined to the frame"))
                    : (root.dockVisible ? qsTr("Desktop preview with a bar and a separate bottom dock")
                                        : qsTr("Desktop preview with the bar only"))

                Bar {
                    id: previewBar
                    objectName: "layoutPreviewBar"
                    readonly property real inset: attachedToTopEdge ? 0 : root.outerSpacing * preview.desktopScale
                    x: inset
                    y: inset
                    width: Math.max(0, preview.width - 2 * inset) / preview.desktopScale
                    scale: preview.desktopScale
                    transformOrigin: Item.TopLeft
                    barHeight: root.barHeight
                    shellBorderEnabled: root.borderWidth > 0
                    shellBorderWidth: root.borderWidth
                    shellBorderRadius: root.cornerRadius
                    connectedFrameEnabled: root.connectedFrameEnabled
                    attachedToTopEdge: connectedFrameEnabled || root.barAttached
                    configurationAvailable: root.serviceAvailable
                    screenName: qsTr("Preview")
                    animationsEnabled: false
                    Accessible.ignored: true
                }

                DesktopEdgesPreview {
                    anchors.fill: parent
                    connectedFrame: root.connectedFrameEnabled
                    railThickness: root.framePage ? railEditor.previewValue : root.railThickness
                    innerRadius: root.framePage ? radiusEditor.previewValue : root.innerRadius
                    dockVisible: root.dockVisible
                    dockPin: root.dockPin
                    desktopScale: preview.desktopScale
                    renderedBarHeight: previewBar.implicitHeight
                    borderWidth: root.borderWidth
                    cornerRadius: root.cornerRadius
                }
            }
        }
    }

    ScrollView {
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
            spacing: 14

            Frame {
                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                padding: 18
                background: Rectangle {
                    color: ShellTheme.card
                    border.color: ShellTheme.outline
                    radius: 16
                }

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    RowLayout {
                        Layout.fillWidth: true
                        Switch {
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

                        Button {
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
                                : root.framePage ? qsTr("Join the bar and any visible dock around each display.")
                                                 : qsTr("Place the dock at the bottom of each display.")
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
                }
            }

            Frame {
                visible: !root.framePage
                Layout.fillWidth: true
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                Layout.bottomMargin: 14
                padding: 18
                background: Rectangle {
                    color: ShellTheme.card
                    border.color: ShellTheme.outline
                    radius: 16
                }

                contentItem: ColumnLayout {
                    spacing: 8

                    Label {
                        id: pinHeading
                        text: qsTr("Pinned application")
                        color: ShellTheme.onSurface
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }

                    RowLayout {
                        Layout.fillWidth: true

                        ComboBox {
                            id: pinPicker
                            objectName: "dockPinPicker"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: 44
                            textRole: "label"
                            valueRole: "id"
                            model: root.pinChoices
                            currentValue: root.dockPin?.desktopId ?? ""
                            displayText: root.dockPin?.name || qsTr("Choose an application")
                            Accessible.name: pinHeading.text
                            enabled: root.serviceAvailable && root.dockPinSupported && !root.busy
                                && root.catalogUsable && count > 0
                            onVisualFocusChanged: { if (visualFocus) scroll.revealControl(pinPicker); }
                            onActivated: index => {
                                const id = valueAt(index);
                                currentValue = Qt.binding(() => root.dockPin?.desktopId ?? "");
                                if (enabled && id && id !== root.dockPin?.desktopId)
                                    root.dockPinRequested(id);
                            }
                        }

                        Button {
                            id: unpin
                            objectName: "unpinDockApp"
                            text: qsTr("Unpin")
                            implicitHeight: 44
                            enabled: root.serviceAvailable && root.dockPinSupported && !root.busy && !!root.dockPin
                            Accessible.name: root.dockPin ? qsTr("Unpin %1").arg(root.dockPin.name) : text
                            onVisualFocusChanged: { if (visualFocus) scroll.revealControl(unpin); }
                            onClicked: root.dockPinRequested("")
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: !root.serviceAvailable ? ""
                            : !root.dockPinSupported ? qsTr("Update the configuration service to pin an application.")
                            : root.catalogStatus === "initializing" ? qsTr("Loading installed applications…")
                            : !root.catalogUsable ? qsTr("The application catalog is unavailable.")
                            : root.dockPin && !root.installedApps[root.dockPin.desktopId]
                                ? qsTr("The pinned application is missing from the catalog.")
                            : root.pinChoices.length === 0 ? qsTr("No other installed applications are available.") : ""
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
                Layout.leftMargin: 24
                Layout.rightMargin: 24
                padding: 18
                background: Rectangle {
                    color: ShellTheme.card
                    border.color: ShellTheme.outline
                    radius: 16
                }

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
