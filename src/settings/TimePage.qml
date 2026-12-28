pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
import HyprShelld.Client
import HyprShelld.UI

Page {
    id: root
    property var desktop: null
    property string hourCycle: "12h"
    property string localeName: ""
    property bool leadingZero: false
    property bool showPeriod: true
    property bool serviceAvailable: false
    property bool preferencesSupported: false
    property bool busy: false
    property string errorText: ""
    property string recoveryState: "normal"
    property bool showSeconds: false
    property bool secondsSupported: false
    property var clockSyncService: systemClockSync
    property var manualClockService: manualClock
    property var systemLocaleService: systemLocale
    property var sharingService: sharing
    property var timeZoneService: systemZone
    property real contentTopMargin: SettingsMetrics.pageTop
    readonly property bool controlsEnabled: serviceAvailable && preferencesSupported && !busy
    readonly property bool secondsEnabled: controlsEnabled && secondsSupported
    signal preferencesRequested(string hourCycle, string localeName, bool leadingZero, bool showPeriod)
    signal resetRequested()
    signal secondsRequested(bool showSeconds)
    objectName: "timePage"
    background: Rectangle { color: ShellTheme.canvas }

    TimeFormatter {
        id: formatter
        hourCycle: root.hourCycle
        localeName: root.localeName
        leadingZero: root.leadingZero
        showPeriod: root.showPeriod
    }
    TimeClock {
        id: clock
        objectName: "timeSettingsClock"
        running: root.visible && root.Window.window !== null
            && root.Window.window.visible && root.Window.window.visibility !== Window.Minimized
        seconds: root.showSeconds
    }
    ClockSync {
        id: systemClockSync
        active: root.clockSyncService === systemClockSync && clock.running
    }
    ManualClock {
        id: manualClock
        active: root.manualClockService === manualClock && clock.running
        onApplied: {
            clock.refresh();
            systemClockSync.refresh();
        }
    }
    SystemTimeLocale {
        id: systemLocale
        active: root.systemLocaleService === systemLocale && clock.running
    }
    TimeFormatSharing {
        id: sharing
        active: root.sharingService === sharing && clock.running
    }
    SystemTimeZone {
        id: systemZone
        active: root.timeZoneService === systemZone && clock.running
        localeName: root.localeName
        onApplied: clock.refresh()
    }

    function savedLocaleIndex() {
        const current = formatter.canonicalLocaleName;
        const choices = formatter.localeOptions;
        for (let index = 0; index < choices.length; ++index)
            if (choices[index].value === current) return index;
        return -1;
    }

    SettingsScrollView {
        id: scroll
        objectName: "timeSettingsScroll"
        anchors.fill: parent
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: SettingsMetrics.sectionGap
            ColumnLayout {
                Layout.fillWidth: true
                Layout.topMargin: root.contentTopMargin
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                spacing: 8
                Label {
                    text: qsTr("Time")
                    color: ShellTheme.onBackground
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                    Accessible.role: Accessible.Heading
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Manage the clock, time zone and regional formats for HyprShelld and this computer.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: !root.serviceAvailable || !root.preferencesSupported
                    text: !root.serviceAvailable ? qsTr("Time preferences are unavailable. Reconnect the settings service to make changes.") : qsTr("Update the settings service to use shared time preferences.")
                    color: ShellTheme.warning
                    wrapMode: Text.Wrap
                }
                Label {
                    Layout.fillWidth: true
                    visible: ["recovered", "defaulted"].includes(root.recoveryState)
                    text: root.recoveryState === "recovered" ? qsTr("Your preferences were restored from their last known good copy.") : qsTr("Saved preferences could not be recovered. Review the defaults before continuing.")
                    color: ShellTheme.warning
                    wrapMode: Text.Wrap
                }
                Label {
                    objectName: "timePreferencesError"
                    Layout.fillWidth: true
                    visible: root.errorText.length > 0
                    text: root.errorText
                    textFormat: Text.PlainText
                    color: ShellTheme.error
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                }
            }
            ClockSyncCard {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                service: root.clockSyncService
                manual: root.manualClockService
                displayFormatter: formatter
                zoneBusy: root.timeZoneService.busy || root.timeZoneService.automaticStatus === "applying"
            }
            TimeZoneCard {
                enabled: !root.manualClockService.busy
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                zones: root.timeZoneService
                displayFormatter: formatter
                now: clock.now
            }
            Frame {
                Layout.fillWidth: true
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                padding: SettingsMetrics.sectionPadding
                background: SettingsSectionBackground {}
                contentItem: ColumnLayout {
                    spacing: SettingsMetrics.rowGap
                    Label {
                        text: qsTr("Display & region")
                        color: ShellTheme.onSurface
                        font.pixelSize: SettingsMetrics.headingSize
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        objectName: "timePreferencesPreview"
                        Layout.fillWidth: true
                        horizontalAlignment: Text.AlignHCenter
                        text: { const preferences = formatter.revision; return formatter.formatTime(clock.now, root.showSeconds); }
                        color: root.desktop?.primary ?? ShellTheme.primary
                        font.family: root.desktop?.fontFamily ?? ShellTheme.fontFamily
                        font.pixelSize: root.width < 450 ? 32 : 44
                        font.weight: Font.DemiBold
                        topPadding: 14
                        bottomPadding: 14
                        wrapMode: Text.Wrap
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
                                text: qsTr("Hour format")
                                color: ShellTheme.onSurface
                                font.pixelSize: 14
                                wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Used by all HyprShelld time displays and schedule selectors.")
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                        }
                        ShellChoice {
                            id: hourFormat
                            objectName: "timeHourCycleSelector"
                            Layout.preferredWidth: root.width < 560 ? 140 : 174
                            implicitHeight: 44
                            model: [qsTr("12-hour"), qsTr("24-hour")]
                            currentIndex: root.hourCycle === "24h" ? 1 : 0
                            enabled: root.controlsEnabled
                            Accessible.name: qsTr("Hour format")
                            onActivated: index => {
                                if (root.controlsEnabled)
                                    root.preferencesRequested(index === 1 ? "24h" : "12h", root.localeName, root.leadingZero, root.showPeriod);
                            }
                        }
                    }
                    TimeFormatSharingRow {
                        service: root.sharingService
                        preferencesBusy: root.busy
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.hourCycle === "12h"
                        spacing: 16
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Leading zero")
                                color: ShellTheme.onSurface
                                font.pixelSize: 14
                                wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Use 09:41 instead of 9:41 in 12-hour time.")
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                        }
                        ShellSwitch {
                            objectName: "timeLeadingZeroSelector"
                            implicitHeight: 44
                            checked: root.leadingZero
                            enabled: root.controlsEnabled && root.hourCycle === "12h"
                            Accessible.name: qsTr("Leading zero in 12-hour time")
                            onClicked: {
                                if (root.controlsEnabled && root.hourCycle === "12h")
                                    root.preferencesRequested(root.hourCycle, root.localeName, checked, root.showPeriod);
                                checked = Qt.binding(() => root.leadingZero);
                            }
                        }
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        visible: root.hourCycle === "12h"
                        spacing: 16
                        ColumnLayout {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Show AM / PM")
                                color: ShellTheme.onSurface
                                font.pixelSize: 14
                                wrapMode: Text.Wrap
                            }
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Use the day-period label from your selected region. Time-entry controls always include it so morning and evening stay distinct.")
                                color: ShellTheme.onSurfaceMuted
                                font.pixelSize: 12
                                wrapMode: Text.Wrap
                            }
                        }
                        ShellSwitch {
                            objectName: "timeShowPeriodSelector"
                            implicitHeight: 44
                            checked: root.showPeriod
                            enabled: root.controlsEnabled && root.hourCycle === "12h"
                            Accessible.name: qsTr("Show AM / PM in time displays")
                            onClicked: {
                                if (root.controlsEnabled && root.hourCycle === "12h")
                                    root.preferencesRequested(root.hourCycle, root.localeName, root.leadingZero, checked);
                                checked = Qt.binding(() => root.showPeriod);
                            }
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: root.hourCycle === "24h"
                        text: qsTr("24-hour time always uses two-digit hours, such as 09:41, without AM or PM.")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 16
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: qsTr("Show seconds")
                            color: ShellTheme.onSurface
                            font.pixelSize: 14
                            wrapMode: Text.Wrap
                        }
                        ShellSwitch {
                            objectName: "timeWidgetShowSeconds"
                            implicitHeight: 44
                            checked: root.showSeconds
                            enabled: root.secondsEnabled
                            Accessible.name: qsTr("Show seconds throughout HyprShelld")
                            onClicked: {
                                if (root.secondsEnabled)
                                    root.secondsRequested(checked);
                                checked = Qt.binding(() => root.showSeconds);
                            }
                        }
                    }
                    Label {
                        objectName: "timeSecondsStatus"
                        Layout.fillWidth: true
                        visible: !root.secondsSupported
                        text: qsTr("Update the settings service to use the shared seconds preference.")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Regional time formatting")
                        font.weight: Font.Medium
                        color: ShellTheme.onSurface
                        wrapMode: Text.Wrap
                    }
                    ShellComboBox {
                        id: region
                        objectName: "timeLocaleSelector"
                        Layout.fillWidth: true
                        implicitHeight: 44
                        model: formatter.localeOptions
                        textRole: "label"
                        valueRole: "value"
                        currentIndex: root.savedLocaleIndex()
                        enabled: root.controlsEnabled
                        Accessible.name: qsTr("Regional time formatting")
                        onActivated: {
                            if (root.controlsEnabled)
                                root.preferencesRequested(root.hourCycle, currentValue, root.leadingZero, root.showPeriod);
                            currentIndex = Qt.binding(() => root.savedLocaleIndex());
                        }
                        contentItem: Label {
                            text: region.displayText
                            color: region.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceDisabled
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                            leftPadding: 8
                            rightPadding: 28
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Follow the system region, or choose how HyprShelld formats time and day periods. This does not change your system language, clock, time zone or other applications.")
                        color: ShellTheme.onSurfaceMuted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        ShellButton {
                            objectName: "timePreferencesReset"
                            text: qsTr("Reset time preferences")
                            implicitHeight: 44
                            enabled: root.controlsEnabled
                            onClicked: root.resetRequested()
                        }
                    }
                }
            }
            SystemTimeLocaleCard {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.leftMargin: SettingsMetrics.pageInset
                Layout.rightMargin: SettingsMetrics.pageInset
                service: root.systemLocaleService
                personalLocale: formatter.canonicalLocaleName
            }
            Item { Layout.preferredHeight: 12 }
        }
    }
}
