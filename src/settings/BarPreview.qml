pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI

Control {
    id: root

    required property int barHeight
    required property bool shellBorderEnabled
    required property int shellBorderWidth
    required property int shellBorderRadius
    property int shellInnerSpacing: 8
    property int shellOuterSpacing: 12
    required property string attachmentMode
    required property bool maximizedWindow
    property bool connectedFrameEnabled: false
    property bool barVisible: true
    property string standaloneBarVisibilityMode: "always"
    property bool floatingWindowOverBar: false
    readonly property bool barReservesSpace: barVisible && (connectedFrameEnabled || maximizedWindow || standaloneBarVisibilityMode === "always")
    readonly property bool barWouldHide: barVisible && !connectedFrameEnabled && !maximizedWindow
        && (standaloneBarVisibilityMode === "auto-hide" || (standaloneBarVisibilityMode === "dodge" && floatingWindowOverBar))
    property bool previewBarRevealed: false
    readonly property bool barShown: barVisible && (!barWouldHide || previewBarRevealed
        || sampleOpen || samplePopout.progress > 0)
    property int railThickness: FrameGeometry.railThickness
    property int innerRadius: FrameGeometry.innerRadius
    property var dockPins: []
    property int dockIconSize: FrameGeometry.dockIconSize
    property int dockItemSpacing: FrameGeometry.defaultDock.itemSpacing
    property string barEdge: "top"
    property string dockEdge: "bottom"
    property string visibilityMode: "always"
    readonly property bool verticalBar: FrameGeometry.vertical(barEdge)
    property bool dockVisible: false
    readonly property bool attachedToTopEdge:
        connectedFrameEnabled || attachmentMode === "always-attached" || maximizedWindow
    required property bool workspaceShowIdentifiers
    required property bool workspaceShowNames
    required property bool workspaceShowApplications
    required property int workspaceMaximumApplications
    required property bool workspaceOccupiedOnly
    required property string workspaceScrollMode
    property var widgetOrder: null
    property var trayPreferences: ({})
    property bool configurationAvailable: true
    property bool workspaceComponentEnabled: true
    property bool timeComponentEnabled: true
    property bool timeShowSeconds: false
    property bool adjusting: false
    property bool animationsEnabled: true

    readonly property bool sampleAvailable: barVisible
    property bool sampleOpen: false
    property string samplePlacement: "right"
    property bool notificationOpen: false
    property string notificationSide: "right"

    function toggleNotification() {
        if (!connectedFrameEnabled)
            return;
        if (!notificationOpen)
            notificationSide = (sampleOpen || samplePopout.progress > 0) && samplePlacement === "left" ? "left" : "right";
        notificationOpen = !notificationOpen;
    }
    property Item sampleTrigger: null

    function closeSample() {
        sampleOpen = false;
        if (sampleTrigger && sampleTrigger.visible)
            sampleTrigger.forceActiveFocus(Qt.OtherFocusReason);
    }

    function clearSample() {
        sampleOpen = false;
        notificationOpen = false;
        if (samplePopout)
            samplePopout.resetMotion();
    }

    onBarEdgeChanged: clearSample()
    onDockEdgeChanged: clearSample()
    onConnectedFrameEnabledChanged: clearSample()
    onSamplePlacementChanged: clearSample()
    onSampleAvailableChanged: { if (!sampleAvailable) clearSample(); }
    onVisibleChanged: { if (!visible) clearSample(); }
    Keys.onEscapePressed: event => {
        event.accepted = root.sampleOpen;
        if (event.accepted)
            root.closeSample();
    }

    Component {
        id: sampleButtonComponent

        BarSampleButton {
            id: sampleButton

            objectName: "previewWidgetButton"
            enabled: samplePopout.hasPanelSpace
            selected: root.sampleOpen
            onClicked: {
                root.sampleTrigger = sampleButton;
                root.sampleOpen = !root.sampleOpen;
            }
        }
    }

    Component {
        id: previewWorkspaceComponent

        WorkspaceSwitcher {
            objectName: "workspaceSwitcher"
            vertical: root.verticalBar
            workspaces: root.previewWorkspaces
            available: true
            outputName: qsTr("Preview")
            showIdentifiers: root.workspaceShowIdentifiers
            showNames: root.workspaceShowNames
            showApplications: root.workspaceShowApplications
            maximumApplications: root.workspaceMaximumApplications
            scrollMode: root.workspaceScrollMode
            interactive: false
            keyboardNavigationEnabled: false
            animationsEnabled: root.animationsEnabled
        }
    }

    component PreviewClock: TimeWidget {
        vertical: root.verticalBar
        currentTime: new Date(1991, 8, 17, 15, 42, 8)
        clockRunning: false
        showSeconds: root.timeShowSeconds
        interactive: false
        keyboardNavigationEnabled: false
        animationsEnabled: root.animationsEnabled
    }

    Component {
        id: previewLauncher
        LauncherButton { interactive: false }
    }
    Component {
        id: previewNotifications
        NotificationButton { enabled: false }
    }
    Component {
        id: previewTray
        SystemTrayWidget {
            preferences: root.trayPreferences
            edge: root.barEdge
            interactive: false
            // Settings never acquires a tray lease or reads running applications.
            items: [
                { token: "cloud", id: "preview-cloud", title: qsTr("Cloud storage"), iconSource: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Cpath fill='%2378b7ff' d='M6 19a5 5 0 0 1-1-10a7 7 0 0 1 13.5 1A4.5 4.5 0 0 1 18 19Z'/%3E%3C/svg%3E" },
                { token: "chat", id: "preview-chat", title: qsTr("Chat"), iconSource: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Cpath fill='%2353c8a5' d='M12 2a10 9 0 1 1-4 17l-5 2 1-5a10 9 0 0 1 8-14'/%3E%3Cpath stroke='white' stroke-width='2' d='M7 9h10M7 13h6'/%3E%3C/svg%3E" }
            ]
        }
    }
    Component { id: previewPower; PowerButton { enabled: false } }
    readonly property var previewFactories: ({
        "launcher": previewLauncher, "workspace-switcher": previewWorkspaceComponent,
        "notifications": previewNotifications, "system-tray": previewTray, "power": previewPower
    })

    component WidgetRegion: BarWidgetRegion {
        id: region
        required property var entries
        required property var factories
        widgetModel: entries.filter(entry => entry.enabled)
        verticalBar: root.verticalBar
        isTray: index => region.widgetModel[index]?.factory === "system-tray"
        canShrink: index => region.canShrinkWidget(region.widgetModel[index])
        widgetDelegate: BarWidgetSlot {
            id: widget
            required property int index
            required property var modelData
            objectName: "barPreviewWidget-" + modelData.id
            height: region.height
            readonly property Component builtin: modelData.factory === "time" ? instanceClock
                : modelData.factory === "audio" || modelData.factory === "microphone" ? instanceDevice
                : modelData.factory === "bluetooth" ? instanceBluetooth
                : modelData.factory === "media" ? instanceMedia
                : modelData.factory === "active-window" ? instanceActiveWindow
                : modelData.factory === "keyboard-layout" ? instanceKeyboardLayout
                : modelData.factory === "keep-awake" ? instanceKeepAwake
                : modelData.factory === "night-light" ? instanceNightLight
                : modelData.factory === "scratch-pad" ? instanceScratchPad
                : modelData.factory === "weather" ? instanceWeather
                : modelData.factory === "privacy-indicator" ? instancePrivacy
                : modelData.factory === "system-monitor" ? instanceSystemMonitor
                : modelData.factory === "network" ? instanceNetwork : region.factories[modelData.factory] || null
            uprightOnSide: region.verticalBar && builtin !== null
            sourceComponent: builtin || namedWidget
            onImplicitWidthChanged: region.scheduleLayout()
            onIndexChanged: region.scheduleLayout()

            Component {
                id: instanceClock
                PreviewClock { widgetSettings: widget.modelData.settings || ({}) }
            }

            Component {
                id: instanceNetwork
                BarNetworkSample { displaySettings: widget.modelData.settings || ({}); edge: root.barEdge }
            }

            Component {
                id: instanceBluetooth
                BarBluetoothSample { displaySettings: widget.modelData.settings || ({}); edge: root.barEdge }
            }

            Component {
                id: instanceActiveWindow
                BarActiveWindowSample {
                    settings: widget.modelData.settings
                    edge: root.barEdge
                }
            }

            Component {
                id: instanceKeyboardLayout
                BarKeyboardLayoutSample {
                    settings: widget.modelData.settings
                    edge: root.barEdge
                }
            }

            Component {
                id: instanceKeepAwake
                BarKeepAwakeSample {
                    settings: widget.modelData.settings
                    edge: root.barEdge
                }
            }

            Component {
                id: instanceNightLight
                BarNightLightSample {
                    settings: widget.modelData.settings
                    edge: root.barEdge
                }
            }

            Component {
                id: instanceScratchPad
                ScratchPadButton {
                    enabled: false
                    edge: root.barEdge
                    displaySettings: Object.assign({}, ScratchPadWidgetSettings.defaults, widget.modelData.settings)
                    hasText: true
                }
            }
            Component {
                id: instanceWeather
                WeatherButton {
                    enabled: false
                    edge: root.barEdge
                    displaySettings: Object.assign({}, WeatherWidgetSettings.defaults, widget.modelData.settings)
                    forecast: WeatherFormat.sample
                }
            }

            Component {
                id: instancePrivacy
                PrivacyIndicatorStrip {
                    interactive: false
                    edge: root.barEdge
                    displaySettings: Object.assign({}, PrivacyIndicatorWidgetSettings.defaults, widget.modelData.settings)
                    monitor: ({
                        available: true, active: true, applications: ["Preview"],
                        devicesAvailable: true, microphoneApplications: ["Preview"], cameraApplications: [],
                        usbCameraAvailable: true, usbCameraCount: 0
                    })
                }
            }

            Component {
                id: instanceSystemMonitor
                BarSystemMonitorSample {
                    settings: widget.modelData.settings
                    edge: root.barEdge
                }
            }

            Component {
                id: instanceMedia
                BarMediaSample {
                    displaySettings: Object.assign({}, MediaWidgetSettings.defaults, widget.modelData.settings)
                    edge: root.barEdge
                }
            }

            Component {
                id: instanceDevice
                BarAudioSample {
                    microphone: widget.modelData.factory === "microphone"
                    displaySettings: widget.modelData.settings || ({})
                    edge: root.barEdge
                }
            }

            Component {
                id: namedWidget
                Item {
                    implicitWidth: Math.min(128, nameLabel.implicitWidth)
                    implicitHeight: nameLabel.implicitHeight
                    Label {
                        id: nameLabel
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        textFormat: Text.PlainText
                        text: widget.modelData.name
                        color: ShellTheme.onSurface
                        elide: Text.ElideRight
                    }
                }
            }
        }
    }

    Component {
        id: defaultWorkspaces
        BarWidgetSlot { uprightOnSide: root.verticalBar; sourceComponent: previewWorkspaceComponent }
    }
    Component {
        id: defaultTime
        BarWidgetSlot { uprightOnSide: root.verticalBar; sourceComponent: Component { PreviewClock {} } }
    }
    Component { id: previewStart; WidgetRegion { entries: root.widgetOrder?.start || []; factories: root.previewFactories } }
    Component { id: previewCenter; WidgetRegion { entries: root.widgetOrder?.center || []; factories: root.previewFactories } }
    Component { id: previewEnd; WidgetRegion { entries: root.widgetOrder?.end || []; factories: root.previewFactories } }

    readonly property var basePreviewWorkspaces: [
        {
            key: "workspace:1",
            workspaceId: 1,
            name: "1",
            numberLabel: "1",
            active: false,
            urgent: false,
            occupied: false,
            applications: []
        },
        {
            key: "workspace:2",
            workspaceId: 2,
            name: "writing",
            numberLabel: "2",
            active: true,
            urgent: false,
            occupied: true,
            applications: [
                {
                    key: "workspace:2:editor",
                    itemKey: "editor",
                    activationKey: "editor",
                    label: qsTr("Editor"),
                    iconSource: "",
                    fallbackInitial: "E",
                    active: true,
                    count: 1,
                    activatable: false
                },
                {
                    key: "workspace:2:files",
                    itemKey: "files",
                    activationKey: "files",
                    label: qsTr("Files"),
                    iconSource: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Cpath fill='%23d8e8ff' d='M3 5h7l2 2h11v12H3z'/%3E%3C/svg%3E",
                    fallbackInitial: "F",
                    active: false,
                    count: 1,
                    activatable: false
                },
                {
                    key: "workspace:2:browser",
                    itemKey: "browser",
                    activationKey: "browser",
                    label: qsTr("Browser"),
                    iconSource: "data:image/svg+xml,%3Csvg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'%3E%3Ccircle cx='12' cy='12' r='9' fill='%237c91ff'/%3E%3Cpath fill='none' stroke='%23ffffff' d='M3 12h18M12 3c3 3 3 15 0 18M12 3c-3 3-3 15 0 18'/%3E%3C/svg%3E",
                    fallbackInitial: "B",
                    active: false,
                    count: 1,
                    activatable: false
                },
                {
                    key: "workspace:2:mail",
                    itemKey: "mail",
                    activationKey: "mail",
                    label: qsTr("Mail"),
                    iconSource: "",
                    fallbackInitial: "M",
                    active: false,
                    count: 1,
                    activatable: false
                },
                {
                    key: "workspace:2:terminal",
                    itemKey: "terminal",
                    activationKey: "terminal",
                    label: qsTr("Terminal"),
                    iconSource: "",
                    fallbackInitial: "T",
                    active: false,
                    count: 1,
                    activatable: false
                }
            ]
        },
        {
            key: "workspace:4",
            workspaceId: 4,
            name: "chat",
            numberLabel: "4",
            active: false,
            urgent: true,
            occupied: true,
            applications: [
                {
                    key: "workspace:4:chat",
                    itemKey: "chat",
                    activationKey: "chat",
                    label: qsTr("Chat"),
                    iconSource: "",
                    fallbackInitial: "C",
                    active: false,
                    count: 3,
                    activatable: false
                }
            ]
        }
    ]
    readonly property var previewWorkspaces:
        root.workspaceOccupiedOnly
            ? root.basePreviewWorkspaces.filter(workspace =>
                workspace.active || workspace.occupied)
            : root.basePreviewWorkspaces
    readonly property real previewScale: barFrame.scale
    readonly property int renderedInnerSpacing: Math.max(
        0, Math.min(32, shellInnerSpacing)
    )
    readonly property int renderedOuterSpacing: Math.max(
        0, Math.min(32, shellOuterSpacing)
    )

    implicitHeight: 286
    padding: 14
    Accessible.role: Accessible.Grouping
    Accessible.name: qsTr("Desktop preview")

    background: Rectangle {
        color: root.palette.base
        radius: 16
        border.color: root.palette.mid
    }

    contentItem: Item {
        id: scene

        clip: true

        Rectangle {
            anchors.fill: parent
            radius: 12
            border.color: Qt.rgba(
                root.palette.highlight.r,
                root.palette.highlight.g,
                root.palette.highlight.b,
                0.28
            )

            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: Qt.rgba(
                        root.palette.highlight.r,
                        root.palette.highlight.g,
                        root.palette.highlight.b,
                        0.24
                    )
                }

                GradientStop {
                    position: 0.56
                    color: root.palette.window
                }

                GradientStop {
                    position: 1
                    color: Qt.rgba(
                        root.palette.mid.r,
                        root.palette.mid.g,
                        root.palette.mid.b,
                        0.7
                    )
                }
            }

            Rectangle {
                width: Math.max(160, parent.width * 0.48)
                height: width
                x: parent.width - width * 0.68
                y: -height * 0.56
                radius: width / 2
                color: root.palette.highlight
                opacity: 0.1
            }

            Rectangle {
                width: Math.max(110, parent.width * 0.28)
                height: width
                x: -width * 0.45
                y: parent.height - height * 0.52
                radius: width / 2
                color: root.palette.highlight
                opacity: 0.07
            }

            Item {
                anchors.fill: parent
                // Keep the floating sample clear until the user moves it to the edge.
                readonly property real clearance: root.barVisible && !root.connectedFrameEnabled
                    && root.standaloneBarVisibilityMode === "dodge" && !root.maximizedWindow && !root.floatingWindowOverBar
                    ? barFrame.margin + previewBar.implicitHeight * barFrame.scale : 0
                anchors.topMargin: root.barEdge === "top" ? clearance : 0
                anchors.bottomMargin: root.barEdge === "bottom" ? clearance : 0
                anchors.leftMargin: root.barEdge === "left" ? clearance : 0
                anchors.rightMargin: root.barEdge === "right" ? clearance : 0
                clip: clearance > 0

                Rectangle {
                    id: primaryWindow
                    objectName: "previewPrimaryWindow"

                    x: root.maximizedWindow ? edgePreview.leftInset
                        : root.floatingWindowOverBar && root.verticalBar
                            ? (root.barEdge === "left" ? 0 : parent.width - width) : Math.max(34, edgePreview.leftInset)
                    y: root.maximizedWindow ? edgePreview.topInset + 1
                        : root.floatingWindowOverBar && !root.verticalBar
                            ? (root.barEdge === "top" ? 0 : parent.height - height) : edgePreview.topInset + 26
                    width: root.maximizedWindow
                        ? Math.max(0, parent.width - edgePreview.leftInset - edgePreview.rightInset)
                        : Math.max(120, parent.width * 0.55)
                    height: root.maximizedWindow
                        ? Math.max(0, parent.height - y - edgePreview.bottomInset)
                        : Math.max(54, parent.height - edgePreview.topInset - 48 - edgePreview.bottomInset)
                    radius: root.maximizedWindow ? 0 : 10
                    color: Qt.rgba(
                        root.palette.base.r,
                        root.palette.base.g,
                        root.palette.base.b,
                        0.88
                    )
                    border.color: root.palette.mid

                    Rectangle {
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                        }

                        height: 25
                        radius: 10
                        color: Qt.rgba(
                            root.palette.text.r,
                            root.palette.text.g,
                            root.palette.text.b,
                            0.06
                        )

                        Rectangle {
                            anchors {
                                left: parent.left
                                leftMargin: 12
                                verticalCenter: parent.verticalCenter
                            }

                            width: 48
                            height: 5
                            radius: 3
                            color: root.palette.placeholderText
                            opacity: 0.45
                        }
                    }
                }

                Rectangle {
                    visible: !root.maximizedWindow
                    x: primaryWindow.x + primaryWindow.width + 14
                    y: primaryWindow.y + 16
                    width: Math.max(70, parent.width - x - 34)
                    height: Math.max(42, primaryWindow.height - 32)
                    radius: 10
                    color: Qt.rgba(
                        root.palette.base.r,
                        root.palette.base.g,
                        root.palette.base.b,
                        0.72
                    )
                    border.color: root.palette.mid

                    Column {
                        id: previewTextLines
                        anchors {
                            left: parent.left
                            right: parent.right
                            top: parent.top
                            margins: 13
                        }

                        spacing: 9

                        Repeater {
                            model: 3

                            Rectangle {
                                required property int index

                                width: previewTextLines.width * (0.9 - index * 0.12)
                                height: 5
                                radius: 3
                                color: root.palette.placeholderText
                                opacity: 0.36
                            }
                        }
                    }
                }
            }

            Item {
                id: barFrame

                objectName: "previewBarFrame"
                visible: root.barShown
                readonly property real margin: root.attachedToTopEdge ? 0 : root.renderedOuterSpacing
                x: root.barEdge === "right" ? parent.width - width * scale - margin : margin
                y: root.barEdge === "bottom" ? parent.height - height * scale - margin : margin
                readonly property real availableLength: Math.max(0, (root.verticalBar ? parent.height : parent.width) - 2 * margin)
                readonly property real availableDepth: root.verticalBar ? parent.width : parent.height
                readonly property real minimumDepth: Math.max(root.railThickness, previewBar.implicitHeight)
                    + root.railThickness + (root.dockVisible ? edgePreview.dockGeometry.bodySize : 0)
                    + samplePopout.preferredPanelHeight + previewBanner.preferredPanelHeight + 2
                readonly property real length: Math.max(560, availableLength,
                    root.widgetOrder ? previewBar.preferredPreviewLength : 0, root.connectedFrameEnabled && availableDepth > 0
                    ? availableLength * minimumDepth / availableDepth : 0)
                // Change axes with the bar itself so wrapped side labels never measure against its new length.
                width: previewBar.vertical ? previewBar.implicitHeight : length
                height: previewBar.vertical ? length : previewBar.implicitHeight
                scale: Math.min(1, availableLength / length)
                transformOrigin: Item.TopLeft

                Bar {
                    id: previewBar

                    objectName: "previewBarVisual"
                    anchors.fill: parent
                    edge: root.barEdge
                    maximized: root.maximizedWindow
                    connectedFrameEnabled: root.connectedFrameEnabled
                    barHeight: root.barHeight
                    shellBorderEnabled: root.shellBorderEnabled
                    shellBorderWidth: root.shellBorderWidth
                    shellBorderRadius: root.shellBorderRadius
                    auxiliaryPlacement: root.samplePlacement
                    auxiliaryEndComponent: root.sampleAvailable ? sampleButtonComponent : null
                    centerComponent: root.widgetOrder ? previewCenter : root.timeComponentEnabled ? defaultTime : null
                    endComponent: root.widgetOrder ? previewEnd : null
                    screenName: qsTr("Preview")
                    configurationAvailable: root.configurationAvailable
                    startComponent: root.widgetOrder ? previewStart : root.workspaceComponentEnabled
                        ? defaultWorkspaces : null
                    animationsEnabled: root.animationsEnabled

                    Behavior on barHeight {
                        enabled: root.animationsEnabled && !root.adjusting

                        NumberAnimation {
                            duration: 180
                            easing.type: Easing.OutCubic
                        }
                    }
                }

                Binding {
                    target: previewBar
                    property: "attachedToTopEdge"
                    value: root.attachedToTopEdge
                }
            }

            Rectangle {
                id: reservedBoundary
                objectName: "barPreviewReservedBoundary"

                readonly property real inset: root.attachedToTopEdge ? edgePreview.sideInset : 18
                readonly property real depth: edgePreview.inset(root.barEdge)
                x: !root.verticalBar ? inset : root.barEdge === "left" ? depth : parent.width - depth
                y: root.verticalBar ? inset : root.barEdge === "top" ? depth : parent.height - depth
                visible: root.barReservesSpace
                width: root.verticalBar ? 1 : Math.max(0, parent.width - 2 * inset)
                height: root.verticalBar ? Math.max(0, parent.height - 2 * inset) : 1
                color: root.palette.highlight
                opacity: 0.45
            }

            Text {
                font.family: ShellTheme.fontFamily
                x: samplePopout.progress > 0 ? edgePreview.leftInset + 4
                    : Math.max(0, parent.width - edgePreview.rightInset - width - 4)
                y: root.barEdge === "bottom" ? parent.height - edgePreview.bottomInset - height - 5
                    : edgePreview.topInset + 5

                objectName: "reservedWorkspaceLabel"
                visible: root.barReservesSpace
                text: root.maximizedWindow
                    ? qsTr("Maximized workspace")
                    : qsTr("Reserved workspace")
                color: root.palette.placeholderText
                font.pixelSize: 11
            }

            DesktopEdgesPreview {
                id: edgePreview
                objectName: "barPreviewEdges"
                popout: root.connectedFrameEnabled ? samplePopout : null
                banner: root.connectedFrameEnabled ? previewBanner : null
                anchors.fill: parent
                connectedFrame: root.connectedFrameEnabled
                railThickness: root.railThickness
                innerRadius: root.innerRadius
                dockVisible: root.dockVisible
                barEdge: root.barEdge
                dockEdge: root.dockEdge
                visibilityMode: root.visibilityMode
                maximized: root.maximizedWindow
                windowOverlaps: root.maximizedWindow
                barReservation: root.barReservesSpace ? barFrame.margin + previewBar.implicitHeight * barFrame.scale
                    + (root.attachedToTopEdge ? 0 : root.renderedInnerSpacing) : 0
                dockPins: root.dockPins
                dockIconSize: root.dockIconSize
                dockItemSpacing: root.dockItemSpacing
                desktopScale: barFrame.scale
                renderedBarHeight: previewBar.implicitHeight
                borderWidth: previewBar.renderedBorderWidth
                cornerRadius: root.shellBorderRadius
            }

            EdgePlane {
                anchors.fill: parent
                edge: root.barEdge

                FrameNotificationBanner {
                    id: previewBanner
                    objectName: "previewNotificationBanner"
                    x: samplePopout.x
                    y: samplePopout.y
                    width: samplePopout.width
                    height: samplePopout.height
                    scale: samplePopout.scale
                    transformOrigin: Item.TopLeft
                    attachment: root.notificationSide
                    barHeight: previewBar.implicitHeight
                    barEdge: root.barEdge
                    dockEdge: root.dockEdge
                    railThickness: root.railThickness
                    innerRadius: root.innerRadius
                    hasDock: edgePreview.dockShown
                    dockAttached: root.maximizedWindow
                    dockWidth: edgePreview.dockLength
                    dockGeometry: edgePreview.dockGeometry
                    popout: samplePopout
                    appName: qsTr("Calendar")
                    summary: qsTr("Meeting reminder")
                    body: qsTr("Your meeting starts in 10 minutes.")
                    requestedOpen: root.connectedFrameEnabled && root.notificationOpen
                    visible: root.connectedFrameEnabled
                    reducedMotion: !root.animationsEnabled
                }

                BarWidgetPopout {
                    id: samplePopout
                    objectName: "previewWidgetPopout"

                    // Work in the same logical coordinates as the miniature bar.
                    x: barFrame.margin
                    y: barFrame.margin
                    width: barFrame.length
                    height: barFrame.scale > 0 ? (parent.height - y) / barFrame.scale : 0
                    scale: barFrame.scale
                    transformOrigin: Item.TopLeft
                    anchorX: previewBar.auxiliaryEndRect.x + previewBar.auxiliaryEndRect.width / 2
                    anchorWidth: previewBar.auxiliaryEndRect.width
                    connectedFrame: root.connectedFrameEnabled
                    attachment: root.samplePlacement
                    bannerProgress: previewBanner.progress
                    bannerSide: previewBanner.attachment
                    barEdge: root.barEdge
                    dockEdge: root.dockEdge
                    railThickness: root.railThickness
                    innerRadius: root.innerRadius
                    hasDock: edgePreview.dockShown
                    dockAttached: root.maximizedWindow
                    dockWidth: edgePreview.dockLength
                    dockGeometry: edgePreview.dockGeometry
                    barEdgeY: previewBar.implicitHeight
                    standaloneDockRect: {
                        if (connectedFrame || !edgePreview.dockShown || scale <= 0)
                            return Qt.rect(0, 0, 0, 0);
                        const rect = FrameGeometry.barRect(barEdge, edgePreview.dockRect, edgePreview.width, edgePreview.height);
                        return Qt.rect((rect.x - x) / scale, (rect.y - y) / scale,
                            rect.width / scale, rect.height / scale);
                    }
                    requestedOpen: root.sampleOpen && root.sampleAvailable
                    reducedMotion: !root.animationsEnabled
                    onDismissRequested: root.closeSample()
                    onHasPanelSpaceChanged: { if (!hasPanelSpace && root.sampleOpen) root.clearSample(); }
                }
            }
        }
    }
}
