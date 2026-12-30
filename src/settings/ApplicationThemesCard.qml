pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var configuration
    required property var client
    readonly property var report: client.status
    readonly property bool supported: configuration.available && configuration.applicationThemesSupported
    readonly property bool syncEnabled: supported && configuration.applicationThemesEnabled
    readonly property bool automatic: configuration.appearanceMode === "automatic"
    readonly property bool following: automatic && configuration.appearanceAutomationSource === "desktop"
    readonly property bool current: supported && report.enabled === syncEnabled
    readonly property bool canRestore: current && !syncEnabled && report.canRestore === true
    readonly property bool canRetry: current && syncEnabled && !following && report.canRetry === true
    readonly property string effective: configuration.available && configuration.effectiveAppearanceSupported
        ? configuration.effectiveAppearanceMode : ""
    readonly property string syncState: {
        if (!supported)
            return "unavailable";
        if (!report.status)
            return client.busy ? "waiting" : "unavailable";
        if (!current || (report.status === "synced" && (following || !effective || report.desktop !== effective))
                || (report.status === "following" && !following))
            return "waiting";
        return report.status;
    }
    readonly property string detail: {
        if (!configuration.available)
            return qsTr("Waiting for the settings service to load your saved appearance.");
        if (!supported)
            return qsTr("The settings service doesn’t support application themes.");
        if (!report.status && !client.busy)
            return qsTr("The application theme service is unavailable. You can still change your saved choice.");
        return syncState === report.status ? report.message || "" : "";
    }
    readonly property string errorText: configuration.lastErrorOperation === "application-themes"
        ? configuration.lastErrorMessage : client.errorText

    function modeLabel(mode: string): string {
        switch (mode) {
        case "light": return qsTr("Light");
        case "dark": return qsTr("Dark");
        case "none": return qsTr("No preference");
        default: return qsTr("Unknown");
        }
    }

    function requestedLabel(): string {
        if (!configuration.available)
            return qsTr("Unknown");
        if (!automatic)
            return modeLabel(configuration.appearanceMode);
        switch (configuration.appearanceAutomationSource) {
        case "desktop": return qsTr("Automatic · Desktop");
        case "schedule": return qsTr("Automatic · Custom schedule");
        case "night-light": return qsTr("Automatic · Night Light");
        default: return qsTr("Automatic");
        }
    }

    objectName: "applicationThemesCard"
    implicitWidth: 560
    padding: SettingsMetrics.sectionPadding
    background: SettingsSectionBackground {}

    component Reading: ColumnLayout {
        id: reading
        required property string caption
        required property string value
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.alignment: Qt.AlignTop
        spacing: 3

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: reading.caption
            font.pixelSize: 12
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
        }
        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: reading.value
            font.pixelSize: 14
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            wrapMode: Text.Wrap
        }
    }

    contentItem: ColumnLayout {
        spacing: Math.min(14, SettingsMetrics.rowGap)

        Label {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: qsTr("Application themes")
            color: ShellTheme.onSurface
            font.pixelSize: SettingsMetrics.headingSize
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Accessible.role: Accessible.Heading
            Accessible.name: text
        }

        SettingsToggleRow {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            controlObjectName: "applicationThemesSwitch"
            title: qsTr("Share the shell’s color mode")
            accessibleName: qsTr("Sync application themes")
            description: root.following
                ? qsTr("Choose Light, Dark, a custom schedule or Night Light to share the shell’s color mode.")
                : qsTr("Apps set to the system theme can follow your saved mode. Turning this off keeps the desktop preference.")
            checked: root.syncEnabled
            enabled: root.supported && !root.configuration.busy
            onValueModified: value => root.configuration.setApplicationThemesEnabled(value)
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            columns: root.availableWidth < 500 ? 1 : 3
            columnSpacing: 16
            rowSpacing: 8
            Reading {
                objectName: "applicationThemesRequested"
                caption: qsTr("Requested appearance")
                value: root.requestedLabel()
            }
            Reading {
                objectName: "applicationThemesEffective"
                caption: qsTr("Effective shell appearance")
                value: root.modeLabel(root.effective)
            }
            Reading {
                objectName: "applicationThemesDesktop"
                caption: qsTr("Desktop preference")
                value: root.modeLabel(root.report.desktop || "")
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 1
            color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.divider
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            columns: root.availableWidth < 500 ? 1 : 2
            columnSpacing: 16
            rowSpacing: 8

            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 3
                Label {
                    objectName: "applicationThemesStatus"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    font.pixelSize: 14
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    color: root.syncState === "synced" || root.syncState === "following"
                        ? ShellTheme.success : ShellTheme.onSurface
                    text: {
                        switch (root.syncState) {
                        case "disabled": return qsTr("Sync is off");
                        case "waiting": return qsTr("Waiting for status");
                        case "following": return qsTr("Following the desktop");
                        case "synced": return qsTr("In sync");
                        case "overridden": return qsTr("Desktop preference changed");
                        case "error": return qsTr("Sync failed");
                        case "verifying": return qsTr("Checking desktop preference");
                        default: return qsTr("Sync unavailable");
                        }
                    }
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
                Label {
                    objectName: "applicationThemesDetail"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: !!text
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    text: root.detail
                }
            }

            ShellButton {
                objectName: "applicationThemesRecovery"
                visible: root.canRestore || root.canRetry || (root.supported && (!root.report.status || !!root.errorText))
                enabled: !root.client.busy && !root.configuration.busy
                implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
                text: root.canRestore ? qsTr("Restore preference")
                    : root.canRetry && root.syncState === "overridden" ? qsTr("Use shell mode")
                    : root.canRetry ? qsTr("Retry") : qsTr("Refresh")
                Accessible.description: root.canRestore
                    ? qsTr("Restore the previous desktop preference if it hasn’t changed.")
                    : root.canRetry ? qsTr("Replace the desktop preference with the saved shell mode.")
                    : qsTr("Check the application theme service again.")
                onClicked: {
                    if (root.canRestore)
                        root.client.restore();
                    else if (root.canRetry)
                        root.client.retry();
                    else
                        root.client.refresh();
                }
            }
        }

        Label {
            objectName: "applicationThemesError"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            visible: !!text
            color: ShellTheme.error
            text: root.errorText
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
