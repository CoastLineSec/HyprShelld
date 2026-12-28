pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.Dock
import HyprShelld.UI
import "components" as Components

// PanelWindow and margins are supplied by Quickshell's runtime backend.
PanelWindow { // qmllint disable uncreatable-type
    id: root

    signal launcherRequested(string outputName)
    signal overviewRequested()
    signal timeSettingsRequested()
    signal lockPrivacyRequested()
    signal inputSettingsRequested()
    signal controlSettingsRequested(string route, string section)
    signal barSettingsRequested()
    signal nightLightSettingsRequested()
    signal bluetoothSettingsRequested()
    signal powerSettingsRequested(string instanceId)
    signal networkSettingsRequested(string section)
    signal popoutRequested(Item trigger, string placement, int kind)
    signal popoutDismissRequested()
    signal popoutClosedCompletely()
    property bool popoutActive: false
    property bool popoutTookFocus: false
    property bool popoutOpen: false
    property int popoutKind: BarWidgetPopout.NoPanel
    property bool mixerExpanded: false
    readonly property bool microphonePanel: popoutKind === BarWidgetPopout.Microphone
    readonly property bool devicePanel: microphonePanel || popoutKind === BarWidgetPopout.Audio
    readonly property bool pluginPanel: popoutKind === BarWidgetPopout.ApproximateLocation
        || popoutKind === BarWidgetPopout.UnitConverter
    readonly property bool panelTakesKeyboard: popoutKind === BarWidgetPopout.Notifications
        || popoutKind === BarWidgetPopout.ControlCenter
        || popoutKind === BarWidgetPopout.ScratchPad
        || popoutKind === BarWidgetPopout.Weather
        || popoutKind === BarWidgetPopout.PrivacyIndicator
        || popoutKind === BarWidgetPopout.NightLight || popoutKind === BarWidgetPopout.KeepAwake
        || popoutKind === BarWidgetPopout.KeyboardLayout || popoutKind === BarWidgetPopout.SystemMonitor
        || popoutKind === BarWidgetPopout.Media || popoutKind === BarWidgetPopout.ActiveWindow
        || popoutKind === BarWidgetPopout.Calendar || popoutKind === BarWidgetPopout.Tray
        || devicePanel || pluginPanel || popoutKind === BarWidgetPopout.Bluetooth || popoutKind === BarWidgetPopout.Network || popoutKind === BarWidgetPopout.Power
    property Item popoutTrigger
    readonly property Components.DeclarativeComponentFactory pluginTrigger: popoutTrigger as Components.DeclarativeComponentFactory
    readonly property Components.ActiveWindowComponent windowTrigger: popoutTrigger as Components.ActiveWindowComponent
    Connections {
        target: root.windowTrigger
        function onTargetValidChanged() {
            if (root.popoutOpen && root.popoutKind === BarWidgetPopout.ActiveWindow && !root.windowTrigger?.targetValid)
                root.popoutDismissRequested();
        }
    }
    readonly property TrayButton trayTrigger: popoutTrigger as TrayButton
    readonly property Components.TimeComponent calendarTrigger: popoutTrigger as Components.TimeComponent
    Connections {
        target: root.calendarTrigger
        function onOpensCalendarChanged() {
            if (root.popoutOpen && root.popoutKind === BarWidgetPopout.Calendar && !root.calendarTrigger?.opensCalendar)
                root.popoutDismissRequested();
        }
    }
    property string popoutPlacement: "right"
    property string samplePlacement: "right"
    property bool sampleEnabled: false
    readonly property bool widgetsAvailable: ConfigClient.available && !fullscreen
        && !(failureNoticeActive && outputName === failureNoticeScreenName)
    TransformWatcher {
        id: triggerWatcher
        a: bar.layoutItem
        b: root.popoutTrigger
    }
    readonly property rect popoutAnchor: FrameGeometry.barAnchor(bar.layoutItem, popoutTrigger,
        Qt.point(sideMargin, outerMargin), triggerWatcher.transform)
    readonly property real popoutBarEdge: outerMargin + bar.implicitHeight
    readonly property Component panelContent: popoutKind === BarWidgetPopout.Calendar ? calendarContent
        : popoutKind === BarWidgetPopout.ActiveWindow ? windowContent
        : popoutKind === BarWidgetPopout.Media ? mediaContent
        : popoutKind === BarWidgetPopout.ControlCenter ? controlCenterContent
        : popoutKind === BarWidgetPopout.Notifications ? notificationsCenter
        : microphonePanel ? microphoneContent
        : popoutKind === BarWidgetPopout.Bluetooth ? bluetoothContent
        : popoutKind === BarWidgetPopout.Power ? powerContent
        : popoutKind === BarWidgetPopout.KeepAwake ? keepAwakeContent
        : popoutKind === BarWidgetPopout.NightLight ? nightLightContent
        : popoutKind === BarWidgetPopout.KeyboardLayout ? keyboardContent
        : popoutKind === BarWidgetPopout.ScratchPad ? scratchPadContent
        : popoutKind === BarWidgetPopout.Weather ? weatherContent
        : popoutKind === BarWidgetPopout.PrivacyIndicator ? privacyContent
        : popoutKind === BarWidgetPopout.SystemMonitor ? monitorContent
        : popoutKind === BarWidgetPopout.Network ? networkContent
        : popoutKind === BarWidgetPopout.Audio ? audioContent
        : popoutKind === BarWidgetPopout.Tray ? trayContent
        : popoutKind === BarWidgetPopout.ApproximateLocation ? areaContent
        : popoutKind === BarWidgetPopout.UnitConverter ? converterContent
        : popoutKind === BarWidgetPopout.Sample ? sampleContent : null
    readonly property int panelWidth: popoutKind === BarWidgetPopout.Calendar ? FrameGeometry.calendarPanelWidth
        : [BarWidgetPopout.ScratchPad, BarWidgetPopout.Weather].includes(popoutKind) ? 384
        : popoutKind === BarWidgetPopout.ActiveWindow ? 264
        : popoutKind === BarWidgetPopout.PrivacyIndicator ? 326
        : [BarWidgetPopout.KeepAwake, BarWidgetPopout.NightLight, BarWidgetPopout.KeyboardLayout, BarWidgetPopout.Power, BarWidgetPopout.Bluetooth].includes(popoutKind) ? 312
        : popoutKind === BarWidgetPopout.SystemMonitor || popoutKind === BarWidgetPopout.Network || popoutKind === BarWidgetPopout.Media ? 348
        : pluginPanel ? 352
        : devicePanel ? FrameGeometry.audioPanelWidth
        : popoutKind === BarWidgetPopout.Tray && trayTrigger ? trayTrigger.panelWidth
        : popoutKind === BarWidgetPopout.ControlCenter ? 406
        : popoutKind === BarWidgetPopout.Notifications ? FrameGeometry.notificationCenterWidth : FrameGeometry.widgetPanelWidth
    property int bluetoothPanelHeight: 240
    property int mediaPanelHeight: 266
    property int keyboardPanelHeight: 200
    property int keepAwakePanelHeight: 356
    property int nightLightPanelHeight: 288
    property int monitorPanelHeight: 310
    property int weatherPanelHeight: 356
    property int privacyPanelHeight: 166
    property int powerPanelHeight: 300
    readonly property int panelHeight: popoutKind === BarWidgetPopout.Calendar ? FrameGeometry.calendarPanelHeight
        : popoutKind === BarWidgetPopout.Weather ? weatherPanelHeight
        : popoutKind === BarWidgetPopout.PrivacyIndicator ? privacyPanelHeight
        : popoutKind === BarWidgetPopout.ScratchPad ? 320
        : popoutKind === BarWidgetPopout.ActiveWindow ? 274
        : popoutKind === BarWidgetPopout.Bluetooth ? bluetoothPanelHeight
        : popoutKind === BarWidgetPopout.KeepAwake ? keepAwakePanelHeight
        : popoutKind === BarWidgetPopout.NightLight ? nightLightPanelHeight
        : popoutKind === BarWidgetPopout.KeyboardLayout ? keyboardPanelHeight
        : popoutKind === BarWidgetPopout.SystemMonitor ? monitorPanelHeight
        : popoutKind === BarWidgetPopout.Media ? mediaPanelHeight
        : popoutKind === BarWidgetPopout.Power ? powerPanelHeight
        : popoutKind === BarWidgetPopout.Network ? 424
        : pluginPanel ? 300
        : microphonePanel ? FrameGeometry.audioPanelHeight(MicrophoneClient.devices.length, MicrophoneClient.deviceError.length > 0)
        : popoutKind === BarWidgetPopout.Audio ? (mixerExpanded ? FrameGeometry.playbackPanelHeight
            : FrameGeometry.audioPanelHeight(AudioClient.devices.length, AudioClient.deviceError.length > 0))
        : popoutKind === BarWidgetPopout.Tray && trayTrigger ? trayTrigger.panelHeight
        : popoutKind === BarWidgetPopout.ControlCenter ? 568
        : popoutKind === BarWidgetPopout.Notifications ? FrameGeometry.notificationCenterHeight : FrameGeometry.widgetPanelHeight

    Component {
        id: windowContent
        ActiveWindowPanel {
            appName: root.windowTrigger?.application ?? ""
            target: root.windowTrigger?.menuTarget ?? null
            destinations: root.windowTrigger?.destinations ?? []
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
                && !!root.windowTrigger?.targetValid
            onActionRequested: (action, destination) => {
                if (enabled)
                    root.windowTrigger?.perform(action, destination);
                root.popoutDismissRequested();
            }
            onDismissRequested: root.popoutDismissRequested()
        }
    }

    Component {
        id: areaContent
        PluginAreaPanel {
            id: areaPanel
            instanceId: root.pluginTrigger?.instanceId ?? ""
            planDigest: root.pluginTrigger?.planDigest ?? ""
            foreground: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
                && !!root.pluginTrigger && areaPanel.Window.active
            request: PluginAreaRequest { active: areaPanel.foreground }
            manual: PluginManualArea {}
        }
    }

    Component {
        id: converterContent
        UnitConverterPanel {
            id: converterPanel
            instanceId: root.pluginTrigger?.instanceId ?? ""
            planDigest: root.pluginTrigger?.planDigest ?? ""
            foreground: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
                && root.pluginTrigger?.panelKind === BarWidgetPopout.UnitConverter && converterPanel.Window.active
            request: UnitConverterClient { active: converterPanel.foreground }
        }
    }

    Component {
        id: audioContent
        AudioPanel {
            audio: AudioClient
            onApplicationsPageChanged: root.mixerExpanded = applicationsPage
            Component.onDestruction: root.mixerExpanded = false
            playbackContent: Component {
                PlaybackMixer { client: PlaybackClient {} }
            }
            enabled: root.popoutOpen && SessionLockState.desktopVisible
        }
    }

    Component {
        id: keepAwakeContent
        KeepAwakePanel {
            id: panel
            trigger: root.popoutTrigger as KeepAwakeButton
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            onDismissRequested: root.popoutDismissRequested()
            onSettingsRequested: if (enabled) root.barSettingsRequested()
            Binding {
                target: root
                property: "keepAwakePanelHeight"
                value: Math.ceil(panel.implicitHeight)
            }
        }
    }

    Component {
        id: nightLightContent
        NightLightPanel {
            id: panel
            trigger: root.popoutTrigger as NightLightButton
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            onDismissRequested: root.popoutDismissRequested()
            onSettingsRequested: if (enabled) root.nightLightSettingsRequested()
            Binding {
                target: root
                property: "nightLightPanelHeight"
                value: Math.ceil(panel.implicitHeight)
            }
        }
    }

    Component {
        id: privacyContent
        PrivacyIndicatorPanel {
            id: panel
            trigger: root.popoutTrigger as PrivacyIndicatorButton
            visible: SessionLockState.desktopVisible
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            onDismissRequested: root.popoutDismissRequested()
            desktopEntries: DesktopEntries.applications.values
            iconResolver: icon => Quickshell.iconPath(icon, true)
            Binding {
                target: root
                property: "privacyPanelHeight"
                value: Math.min(420, Math.ceil(panel.implicitHeight))
            }
        }
    }

    Component {
        id: weatherContent
        WeatherPanel {
            id: panel
            Binding {
                target: root
                property: "weatherPanelHeight"
                value: Math.ceil(panel.implicitHeight)
            }
            readonly property WeatherButton button: root.popoutTrigger as WeatherButton
            pinnedPlace: button?.placeId ?? ""
            weather: WeatherClient
            visible: SessionLockState.desktopVisible
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            onDismissRequested: root.popoutDismissRequested()
        }
    }

    Component {
        id: scratchPadContent
        ScratchPadPanel {
            pad: ScratchPad
            visible: SessionLockState.desktopVisible
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            onDismissRequested: root.popoutDismissRequested()
        }
    }

    Component {
        id: keyboardContent
        KeyboardLayoutPanel {
            id: panel
            readonly property KeyboardLayoutButton button: root.popoutTrigger as KeyboardLayoutButton
            keyboard: button?.keyboard ?? null
            deviceName: button?.deviceName ?? ""
            switching: button?.switching ?? false
            error: button?.error ?? ""
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            onLayoutRequested: index => {
                if (enabled)
                    button?.layoutRequested(index);
            }
            onDismissRequested: root.popoutDismissRequested()
            onSettingsRequested: if (enabled) root.inputSettingsRequested()
            Binding {
                target: root
                property: "keyboardPanelHeight"
                value: Math.ceil(panel.implicitHeight)
            }
        }
    }

    Component {
        id: monitorContent
        SystemMonitorPanel {
            id: panel
            trigger: root.popoutTrigger as SystemMonitorButton
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            Binding {
                target: root
                property: "monitorPanelHeight"
                value: Math.min(560, Math.max(1, panel.implicitHeight))
            }
        }
    }

    Component {
        id: mediaContent
        MediaPanel {
            id: panel
            media: root.media
            showArtwork: (root.popoutTrigger as MediaButton)?.displaySettings?.showArtwork ?? false
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            Binding {
                target: root
                property: "mediaPanelHeight"
                value: Math.min(350, Math.max(1, panel.implicitHeight))
            }
        }
    }

    Component {
        id: bluetoothContent
        BluetoothPanel {
            id: panel
            bluetooth: root.bluetooth
            preferences: ConfigClient
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            Binding {
                target: root
                property: "bluetoothPanelHeight"
                value: Math.min(390, Math.max(1, panel.implicitHeight))
            }
            onSettingsRequested: root.bluetoothSettingsRequested()
        }
    }

    Component {
        id: powerContent
        PowerPanel {
            id: panel
            battery: PowerBattery.battery
            displaySettings: (root.popoutTrigger as PowerButton)?.displaySettings ?? PowerWidgetSettings.defaults
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            actions: PowerActions { active: panel.enabled }
            powerProfiles: PowerProfiles { active: panel.enabled }
            backlight: Backlight { active: panel.enabled && !panel.confirming }
            Binding {
                target: root
                property: "powerPanelHeight"
                // Effective visibility changes the measured rows as the panel opens.
                delayed: true
                value: Math.min(360 + panel.batterySummaryHeight + panel.brightnessHeight + panel.profileSelectorHeight,
                                Math.max(1, panel.implicitHeight))
            }
            Connections {
                target: root
                function onPopoutTriggerChanged() { panel.pending = ""; }
            }
            onSettingsRequested: root.powerSettingsRequested((root.popoutTrigger as PowerButton)?.instanceId ?? "")
            onDismissRequested: root.popoutDismissRequested()
        }
    }
    Component {
        id: networkContent
        NetworkPanel {
            id: networkPanel
            displaySettings: (root.popoutTrigger as NetworkButton)?.displaySettings ?? ({})
            network: root.network
            enabled: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            wifi: WifiClient { active: networkPanel.enabled }
            onSettingsRequested: root.networkSettingsRequested("")
            onSharingRequested: section => root.networkSettingsRequested(section)
        }
    }

    Component {
        id: microphoneContent
        AudioPanel {
            microphone: true
            audio: MicrophoneClient
            enabled: root.popoutOpen && SessionLockState.desktopVisible
        }
    }

    Component {
        id: trayContent
        TrayPanel {
            trigger: root.trayTrigger
            client: TrayClient
            onDismissRequested: root.popoutDismissRequested()
        }
    }

    Component {
        id: calendarContent
        BarCalendarMonth {
            id: calendar
            active: root.popoutOpen && SessionLockState.desktopVisible
            clockSummary: root.calendarTrigger?.clockSummary ?? null
            initialClock: root.calendarTrigger?.quickClock ?? false
            localEventsVisible: !!root.calendarTrigger
                && root.calendarTrigger.faceSettings.showLocalEvents !== false
            agendaStatus: reader.status
            agendaCached: reader.cached
            occupiedDays: reader.occupiedDays
            events: reader.events
            quickWritable: reader.writable && reader.nativeDefault && calendar.localEventsVisible
            mutationBusy: reader.mutationBusy
            mutationError: reader.mutationError
            onAddEventRequested: (day, title, allDay, startTime, endTime) =>
                reader.addEvent(day, title, allDay, startTime, endTime)
            onDeleteEventRequested: (day, event, scope) => reader.deleteEvent(day, event, scope)
            onResetMutationErrorRequested: reader.clearMutationError()
            BarAgendaReader {
                id: reader
                localVisible: calendar.localEventsVisible
                sharedCalendars: root.calendarTrigger?.faceSettings?.sharedCalendars ?? []
                nativeDefault: handoff.active && handoff.route === "calendard"
                onMutationSucceeded: calendar.finishMutation()
                query: calendar.active && calendar.visible && !calendar.showingClock
                    && root.calendarTrigger && calendar.firstDate && calendar.lastDate
                    ? (calendar.agendaDate ? [calendar.firstDate, calendar.lastDate, calendar.agendaDate]
                        : [calendar.firstDate, calendar.lastDate]) : []
            }
            readonly property var calendardComponent: ComponentConfigClient.available
                ? ComponentConfigClient.snapshot.components?.["io.github.coastlinesec.hyprshelld.calendard"] : null
            weekStart: calendardComponent?.settings?.weekStart ?? "follow-region"
            calendarAppRoute: handoff.route
            calendarApps: handoff.choices
            handoffBusy: handoff.busy
            handoffError: handoff.errorText
            onOpenDayRequested: date => handoff.openDay(date)
            onAppChoicesRequested: handoff.refresh()
            onDefaultAppRequested: desktopId => handoff.choose(desktopId)
            CalendarAppHandoff {
                id: handoff
                active: calendar.active && calendar.visible && calendar.showingAgenda
                selectedDay: calendar.agendaDate
                calendardEnabled: calendar.calendardComponent?.enabled === true
                onChoiceSaved: calendar.finishChoosingApp()
                onOpened: { if (active) root.popoutDismissRequested(); }
            }
            onTimeSettingsRequested: root.timeSettingsRequested()
            Connections {
                target: root
                function onPopoutTriggerChanged() {
                    if (calendar.active)
                        calendar.resetForOpening();
                }
            }
        }
    }

    Component {
        id: controlCenterContent
        ControlCenter {
            id: center
            foreground: root.popoutOpen && root.widgetsAvailable && SessionLockState.desktopVisible
            preferences: ConfigClient
            network: root.network
            bluetooth: root.bluetooth
            audio: AudioClient
            backlight: Backlight { active: center.foreground }
            notifications: NotificationBannerClient
            windowLayout: CompositorClient.windowsValues["hyprland.general.layout"] ?? ""
            onSettingsRequested: (route, section) => {
                if (center.foreground)
                    root.controlSettingsRequested(route, section);
            }
            onPowerRequested: {
                if (center.foreground)
                    root.popoutRequested(root.popoutTrigger, root.popoutPlacement, BarWidgetPopout.Power);
            }
            onNotificationsRequested: {
                if (center.foreground && NotificationBannerClient.available)
                    root.popoutRequested(root.popoutTrigger, root.popoutPlacement, BarWidgetPopout.Notifications);
            }
        }
    }

    Component {
        id: notificationsCenter
        NotificationCenter {
            entries: NotificationBannerClient
            available: NotificationBannerClient.available
            historyEnabled: NotificationBannerClient.historyEnabled
            historyEntries: NotificationBannerClient.historyEntries
            onLockPrivacyRequested: root.lockPrivacyRequested()
            onClearHistoryRequested: NotificationBannerClient.clearHistory()
            onDismissRequested: key => NotificationBannerClient.dismissNotification(key)
            onActionRequested: (token, index) => NotificationBannerClient.invokeAction(token, index)
            onCloseRequested: root.popoutDismissRequested()
        }
    }
    Component {
        id: sampleContent
        WidgetPopoutSample { onDismissRequested: root.popoutDismissRequested() }
    }

    property var modelData
    property bool connectedFrameEnabled: false
    readonly property string edge: connectedFrameEnabled ? ConfigClient.connectedFrameBarEdge : ConfigClient.standaloneBarEdge
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property int thickness: bar.implicitHeight
    required property string visibilityMode
    property PanelWindowTracker windowTracker
    readonly property bool maximized: visibleWorkspaceCoveringMode === 1
    readonly property bool fullscreen: visibleWorkspaceCoveringMode === 2
    readonly property bool dynamicVisibility: !maximized && visibilityMode !== "always"
    readonly property bool wantsHidden: dynamicVisibility && (visibilityMode === "auto-hide"
        || (visibilityMode === "dodge" && !!windowTracker?.barOverlaps(outputName, edge,
            thickness, outerMargin, modelData?.width ?? 0, modelData?.height ?? 0)))
    readonly property bool showingFailureNotice: failureNoticeActive
        && outputName === failureNoticeScreenName

    // Keep a real bar frame visible until startup reporting resolves. This
    // covers login context discovery that completes after the first frame.
    // Keep an always-visible bar mapped beneath true fullscreen so its original
    // reservation survives. Dynamic bars release their overlay and input.
    readonly property bool shouldShow: fullscreen ? !dynamicVisibility
        : !wantsHidden || startupReveal.active || revealLease.revealed || touchReveal.running || showingFailureNotice
    // Showing a PanelWindow creates its layer immediately. Apply margins, layer
    // and exclusive-zone bindings before a hidden bar remaps on maximize.
    visible: false
    Binding {
        target: root
        property: "visible"
        value: root.shouldShow
        delayed: true
    }

    BarStartupReveal {
        id: startupReveal
        reporter: startupReporter
        firstFramePresented: root.firstFramePresented
    }
    BarRevealLease {
        id: revealLease
        autoHideEnabled: root.dynamicVisibility && !root.fullscreen
        bodyHovered: bodyHover.hovered
        popoutActive: root.popoutActive
        floatingGap: root.outerMargin
    }
    onEdgeChanged: {
        revealLease.reset();
        touchReveal.stop();
    }
    onDynamicVisibilityChanged: { if (!dynamicVisibility) touchReveal.stop(); }
    onFullscreenChanged: { if (fullscreen) touchReveal.stop(); }

    function setEdgeHovered(hovered: bool) { revealLease.edgeHovered = hovered; }
    function revealOnTap() { touchReveal.restart(); }

    // A touch user lifts the first finger before using a bar control.
    Timer { id: touchReveal; interval: 1800 }
    readonly property bool pointerInsideBar: bodyHover.hovered
    HoverHandler { id: bodyHover; parent: bar }
    required property bool shellDegraded
    required property string healthSummary
    required property bool failureNoticeActive
    required property string failureNoticeScreenName
    required property string failureNoticeText
    required property var workspaceSource
    property var media: null
    property var bluetooth: null
    property var keyboardSource: null
    property var systemMonitor: null
    property var captureMonitor: null
    property var network: null
    property int shellInnerSpacing: 8
    property int shellOuterSpacing: 12
    readonly property int configuredInnerSpacing: Math.max(
        0, Math.min(32, shellInnerSpacing)
    )
    readonly property int configuredOuterSpacing: Math.max(
        0, Math.min(32, shellOuterSpacing)
    )
    readonly property string outputName: root.modelData
        ? root.modelData.name
        : ""
    readonly property int visibleWorkspaceCoveringMode:
        root.workspaceSource && root.workspaceSource.available
            ? root.workspaceSource.coveringModeForOutput(root.outputName) : 0
    readonly property bool attachedToTopEdge:
        root.connectedFrameEnabled || ConfigClient.barAttachmentMode === "always-attached"
            || root.maximized
    // Quickshell initially assumes its committed Wayland margins are zero.
    // Map with those margins so a first Configd or workspace update to zero
    // cannot leave an earlier floating gap installed on the compositor.
    property bool firstFramePresented: false
    readonly property int outerMargin: !root.firstFramePresented || root.attachedToTopEdge
        ? 0 : root.configuredOuterSpacing
    readonly property int sideMargin: root.outerMargin
    readonly property int inwardSpacing: !root.firstFramePresented || root.attachedToTopEdge
        ? 0 : root.configuredInnerSpacing
    property var componentRegions: ({ start: [], center: [], end: [] })

    readonly property var bluetoothWidgets: componentRegions.start.concat(componentRegions.center, componentRegions.end)
        .filter(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.bluetooth"
            && instance.factory === "bluetooth" && BluetoothWidgetSettings.valid(instance.settings))
    readonly property bool hasBluetoothWidget: bluetoothWidgets.length > 0
    readonly property bool hasBluetoothReadout: bluetoothWidgets.some(instance =>
        instance.settings.display === "count" || instance.settings.display === "battery")
    readonly property bool showsWindowTitles: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.active-window"
            && instance.factory === "active-window" && instance.settings?.showTitle === true))
    readonly property bool hasKeepAwakeWidget: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.keep-awake"
            && instance.factory === "keep-awake"))
    readonly property bool hasPowerWidget: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.power"
            && instance.factory === "power"))
    readonly property var keyboardWidgets: [componentRegions.start, componentRegions.center, componentRegions.end]
        .map(region => region.filter(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.keyboard-layout"
            && instance.factory === "keyboard-layout" && KeyboardLayoutWidgetSettings.valid(instance.settings)))
    readonly property var keyboardSelectors: [].concat(...keyboardWidgets).map(instance => instance.settings.keyboard ?? "")
    readonly property bool hasLockIndicators: keyboardWidgets.some(region =>
        region.some(instance => instance.settings.showCapsLock || instance.settings.showNumLock))
    readonly property bool hasSystemMonitor: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.system-monitor"
            && instance.factory === "system-monitor" && SystemMonitorWidgetSettings.valid(instance.settings)))
    readonly property var privacyIndicators: componentRegions.start.concat(componentRegions.center, componentRegions.end)
        .filter(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.privacy-indicator"
            && instance.factory === "privacy-indicator" && PrivacyIndicatorWidgetSettings.valid(instance.settings))
    readonly property bool hasPrivacyIndicator: privacyIndicators.length > 0
    readonly property bool hasUsbCameraCheck: privacyIndicators.some(instance => instance.settings.checkUsbCameras === true)
    readonly property var barGpuDevices: {
        const devices = [];
        for (const region of [componentRegions.start, componentRegions.center, componentRegions.end]) {
            for (const instance of region) {
                if (instance.componentId === "io.github.coastlinesec.hyprshelld.system-monitor"
                        && instance.factory === "system-monitor" && SystemMonitorWidgetSettings.valid(instance.settings)
                        && ["gpu", "all"].includes(instance.settings.metrics))
                    devices.push(instance.settings.gpuDevice);
            }
        }
        return devices;
    }
    readonly property bool hasNetworkWidget: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.network"
            && instance.factory === "network"))
    readonly property bool hasTrayWidget: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.system-tray"
            && instance.factory === "system-tray"))
    readonly property bool hasNotificationsWidget: [componentRegions.start, componentRegions.center, componentRegions.end]
        .some(region => region.some(instance => instance.componentId === "io.github.coastlinesec.hyprshelld.notifications"))

    function refreshComponentRegions() {
        root.componentRegions = {
            start: ComponentRuntimeClient.barInstances("main", root.outputName, "start"),
            center: ComponentRuntimeClient.barInstances("main", root.outputName, "center"),
            end: ComponentRuntimeClient.barInstances("main", root.outputName, "end")
        };
    }

    Component.onCompleted: root.refreshComponentRegions()
    onOutputNameChanged: root.refreshComponentRegions()
    Connections {
        target: ComponentRuntimeClient
        function onPlanChanged() { root.refreshComponentRegions(); }
        function onPlanStateChanged() { root.refreshComponentRegions(); }
    }

    screen: modelData
    color: "transparent"
    aboveWindows: true
    implicitHeight: vertical ? 0 : thickness
    implicitWidth: vertical ? thickness : 0
    exclusionMode: root.connectedFrameEnabled ? ExclusionMode.Ignore
        : root.dynamicVisibility ? ExclusionMode.Normal : ExclusionMode.Auto

    anchors {
        top: root.edge !== "bottom"
        bottom: root.edge !== "top"
        left: root.edge !== "right"
        right: root.edge !== "left"
    }

    property margins barMargins
    barMargins.top: root.edge === "bottom" ? root.inwardSpacing : root.outerMargin
    barMargins.bottom: root.edge === "top" ? root.inwardSpacing : root.outerMargin
    barMargins.left: root.edge === "right" ? root.inwardSpacing : root.outerMargin
    barMargins.right: root.edge === "left" ? root.inwardSpacing : root.outerMargin
    Binding {
        target: root
        property: "margins"
        value: root.barMargins
    }

    surfaceFormat.opaque: false

    WlrLayershell.layer: root.dynamicVisibility ? WlrLayer.Overlay : WlrLayer.Top
    WlrLayershell.namespace: "hyprshelld:bar"
    // Acquire the keyboard on the already-mapped window where the user clicked.
    // Once focused, on-demand mode lets the panel or application take focus.
    WlrLayershell.keyboardFocus: !root.popoutActive || root.panelTakesKeyboard ? WlrKeyboardFocus.None
        : root.popoutTookFocus ? WlrKeyboardFocus.OnDemand : WlrKeyboardFocus.Exclusive
    readonly property bool barWindowActive: bar.Window.active
    onBarWindowActiveChanged: {
        if (popoutActive && barWindowActive)
            popoutTookFocus = true;
    }
    onPopoutActiveChanged: { popoutTookFocus = popoutActive && barWindowActive; }

    mask: Region {
        item: root.fullscreen ? null : bar
        topLeftRadius: bar.attachedToTopEdge && (root.edge === "top" || root.edge === "left") ? 0 : bar.renderedOuterCornerRadius
        topRightRadius: bar.attachedToTopEdge && (root.edge === "top" || root.edge === "right") ? 0 : bar.renderedOuterCornerRadius
        bottomLeftRadius: bar.attachedToTopEdge && (root.edge === "bottom" || root.edge === "left") ? 0 : bar.renderedOuterCornerRadius
        bottomRightRadius: bar.attachedToTopEdge && (root.edge === "bottom" || root.edge === "right") ? 0 : bar.renderedOuterCornerRadius
    }

    Bar {
        id: bar
        onOverviewRequested: root.overviewRequested()
        animationsEnabled: ControlMetrics.motionEnabled
        visible: !root.fullscreen
        edge: root.edge
        maximized: root.maximized

        focus: root.popoutActive
        Keys.onEscapePressed: event => {
            event.accepted = root.popoutOpen;
            if (event.accepted)
                root.popoutDismissRequested();
        }

        anchors.fill: parent
        connectedFrameEnabled: root.connectedFrameEnabled
        barHeight: ConfigClient.barHeight
        shellBorderEnabled: ConfigClient.shellBorderEnabled
        shellBorderWidth: ConfigClient.shellBorderWidth
        shellBorderRadius: ConfigClient.shellBorderRadius
        screenName: root.modelData ? root.modelData.name : ""
        configurationAvailable: ConfigClient.available
        auxiliaryPlacement: root.sampleEnabled ? root.samplePlacement : "right"
        auxiliaryEndComponent: root.sampleEnabled ? sampleButton : root.widgetsAvailable ? controlTrigger : null
        startComponent: Component {
            Components.BarComponentHost {
                verticalBar: bar.vertical
                barEdge: root.edge
                instances: root.componentRegions.start
                selectedTrigger: root.popoutOpen ? root.popoutTrigger : null
                onPanelRequested: (trigger, kind) => root.popoutRequested(trigger, "left", kind)
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                media: root.media
                bluetooth: root.bluetooth
                keyboardSource: root.keyboardSource
                systemMonitor: root.systemMonitor
                captureMonitor: root.captureMonitor
                network: root.network
                interactive: true
                keyboardNavigationEnabled: false
                height: bar.barHeight

                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
            }
        }
        centerComponent: Component {
            Components.BarComponentHost {
                verticalBar: bar.vertical
                barEdge: root.edge
                instances: root.componentRegions.center
                selectedTrigger: root.popoutOpen ? root.popoutTrigger : null
                onPanelRequested: (trigger, kind) => root.popoutRequested(trigger, "center", kind)
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                media: root.media
                bluetooth: root.bluetooth
                keyboardSource: root.keyboardSource
                systemMonitor: root.systemMonitor
                captureMonitor: root.captureMonitor
                network: root.network
                interactive: true
                keyboardNavigationEnabled: false
                height: bar.barHeight

                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
            }
        }
        endComponent: Component {
            Components.BarComponentHost {
                verticalBar: bar.vertical
                barEdge: root.edge
                instances: root.componentRegions.end
                selectedTrigger: root.popoutOpen ? root.popoutTrigger : null
                onPanelRequested: (trigger, kind) => root.popoutRequested(trigger, "right", kind)
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                media: root.media
                bluetooth: root.bluetooth
                keyboardSource: root.keyboardSource
                systemMonitor: root.systemMonitor
                captureMonitor: root.captureMonitor
                network: root.network
                interactive: true
                keyboardNavigationEnabled: false
                height: bar.barHeight

                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
            }
        }
        shellDegraded: root.shellDegraded
        healthSummary: root.healthSummary
        failureNoticeVisible: root.failureNoticeActive
            && root.modelData
            && root.modelData.name === root.failureNoticeScreenName
        failureNoticeText: root.failureNoticeText
    }

    Component {
        id: controlTrigger

        ShellAction {
            id: trigger
            objectName: "barControlCenter"
            implicitWidth: 34
            glyph: "sliders-horizontal"
            glyphSize: 19
            Binding {
                target: trigger.contentItem
                property: "rotation"
                value: root.vertical ? -90 : 0
            }
            hint: qsTr("Control Center")
            enabled: root.widgetsAvailable && SessionLockState.desktopVisible
            checked: root.popoutOpen && root.popoutTrigger === trigger
            onClicked: root.popoutRequested(trigger, "right", BarWidgetPopout.ControlCenter)
        }
    }

    Component {
        id: sampleButton

        BarSampleButton {
            id: sampleTrigger
            selected: root.popoutOpen && root.popoutKind === BarWidgetPopout.Sample
            focusPolicy: Qt.NoFocus
            onClicked: root.popoutRequested(sampleTrigger, root.samplePlacement, BarWidgetPopout.Sample)
        }
    }

    Connections {
        target: root.firstFramePresented ? null : bar.Window.window
        function onFrameSwapped() { root.firstFramePresented = true; }
    }

    LoginStartupReporter {
        id: startupReporter
        surface: bar
        outputName: root.outputName
    }

    Binding {
        target: bar
        property: "attachedToTopEdge"
        value: root.attachedToTopEdge
    }
}
