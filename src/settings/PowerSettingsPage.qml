pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

SettingsScrollView {
    id: root
    objectName: "powerSettingsPage"

    required property var order
    required property var snapshot
    required property var catalog
    required property bool hibernateSupported
    required property var powerProfiles
    required property var chargeLimits
    required property var warningPreferences
    required property bool writable
    required property bool busy
    required property string errorText
    property string instanceId: ""
    readonly property string componentId: "io.github.coastlinesec.hyprshelld.power"
    readonly property var entry: Array.from(catalog || []).find(item =>
        item.id === componentId && item.origin === "system" && item.runtime?.factory === "power")
    readonly property var record: snapshot?.components?.[componentId]
    readonly property bool matched: !!entry && !!record
        && entry.packageDigest === record.packageDigest && entry.activationSupported !== false
    readonly property var rows: !order ? [] : [ ...order.start, ...order.center, ...order.end ]
        .filter(item => item.factory === "power")
    readonly property int selectedIndex: instanceId ? rows.findIndex(item => item.id === instanceId) : (rows.length ? 0 : -1)
    readonly property var row: rows[selectedIndex] || null
    readonly property var definitions: Array.from(entry?.settingsDefinitions || [])
        .filter(item => item.scope === "instance" && item.type === "boolean"
            && (item.key !== "showHibernate" || root.hibernateSupported))
    readonly property bool canEdit: writable && !busy && !!order && !order.protectedLayout && matched

    signal brightnessRequested()
    signal instanceRequested(string id)
    signal enableRequested(string digest, bool value)
    signal addRequested(string digest)
    signal saveRequested(var changes)

    function chargeLimitDetail(battery): string {
        if (battery.busy)
            return qsTr("Changing the charge limit…");
        if (!battery.writable)
            return qsTr("Showing the last confirmed setting.");
        if (!battery.enabled)
            return qsTr("Use the battery’s charge limit to reduce wear while plugged in.");
        if (battery.startThreshold >= 0 && battery.endThreshold >= 0)
            return qsTr("Charging starts below %1% and stops at %2%.").arg(battery.startThreshold).arg(battery.endThreshold);
        if (battery.endThreshold >= 0)
            return qsTr("Charging stops at %1%.").arg(battery.endThreshold);
        if (battery.startThreshold >= 0)
            return qsTr("Charging starts below %1%.").arg(battery.startThreshold);
        return qsTr("The battery manages its charging limit.");
    }

    function capacityText(wattHours): string {
        if (wattHours === undefined)
            return qsTr("Unavailable");
        if (wattHours < 0.1)
            return qsTr("<%1 Wh").arg((0.1).toLocaleString(locale, "f", 1));
        return qsTr("%1 Wh").arg(wattHours.toLocaleString(locale, "f", 1));
    }

    function placementLabel(item) {
        const region = item.region === "start" ? qsTr("Start") : item.region === "center" ? qsTr("Center") : qsTr("End");
        return qsTr("%1 · position %2").arg(region).arg(item.position);
    }

    function editInstance(key, value) {
        if (!canEdit || !row?.available || typeof value !== "boolean")
            return;
        const instance = snapshot.instances[row.id];
        if (order.revision !== snapshot.revision || instance?.componentId !== componentId)
            return;
        const next = JSON.parse(JSON.stringify(snapshot));
        if (key === "enabled")
            next.instances[row.id].enabled = value;
        else if (definitions.some(definition => definition.key === key))
            next.instances[row.id].settings[key] = value;
        else
            return;
        saveRequested(next);
    }

    clip: true
    contentWidth: availableWidth
    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

    component Heading: Label {
        Layout.fillWidth: true
        Layout.topMargin: 12
        color: ShellTheme.onSurface
        font.pixelSize: 20
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        Accessible.role: Accessible.Heading
    }

    component BatteryMetric: ColumnLayout {
        id: metric
        required property string label
        required property string value
        Layout.fillWidth: true
        Layout.alignment: Qt.AlignTop
        spacing: 2
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("%1: %2").arg(label).arg(value)
        Label {
            Layout.fillWidth: true
            text: metric.label
            color: ShellTheme.onSurfaceMuted
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
        Label {
            Layout.fillWidth: true
            text: metric.value
            color: ShellTheme.onSurface
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            Accessible.ignored: true
        }
    }

    component Option: RowLayout {
        id: option
        required property string label
        property string detail: ""
        required property bool value
        required property string controlName
        signal chosen(bool newValue)
        Layout.fillWidth: true
        spacing: 18

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2
            Label {
                Layout.fillWidth: true
                text: option.label
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                visible: text.length > 0
                text: option.detail
                textFormat: Text.PlainText
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }
        }
        ShellSwitch {
            objectName: option.controlName
            checked: option.value
            Accessible.name: option.label
            Accessible.description: option.detail
            onClicked: {
                const desired = checked;
                // Keep showing the confirmed value while the change is pending.
                checked = Qt.binding(() => option.value);
                option.chosen(desired);
            }
        }
    }

    ColumnLayout {
        width: Math.max(0, Math.min(root.availableWidth, 820) - 2 * SettingsMetrics.pageInset)
        x: (root.availableWidth - width) / 2
        spacing: SettingsMetrics.sectionGap

        Heading {
            text: qsTr("Power")
            Layout.topMargin: SettingsMetrics.pageTop
            color: ShellTheme.onBackground
            font.pixelSize: SettingsMetrics.titleSize
            font.weight: SettingsMetrics.titleWeight
        }
        ShellButton {
            objectName: "powerDisplayBrightness"
            text: qsTr("Display brightness…")
            icon.name: "display-brightness"
            Accessible.description: qsTr("Open Displays to adjust the built-in backlight.")
            onClicked: root.brightnessRequested()
        }
        PowerProfileSelector {
            Layout.fillWidth: true
            provider: root.powerProfiles
            explainUnavailable: true
        }
        Option {
            controlName: "batteryWarningsSwitch"
            label: qsTr("Low and critical battery notifications")
            detail: !root.warningPreferences.available
                ? qsTr("Reconnect the configuration service to change battery notifications.")
                : !root.warningPreferences.batteryWarningsSupported
                ? qsTr("Update the configuration service to change battery notifications.")
                : qsTr("Notify when a discharging battery or UPS reaches a low or critical level.")
            value: root.warningPreferences.batteryWarningsEnabled
            enabled: root.warningPreferences.batteryWarningsSupported && !root.warningPreferences.busy
            onChosen: newValue => root.warningPreferences.setBatteryWarningsEnabled(newValue)
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.warningPreferences.lastErrorOperation === "battery-warnings-enabled"
                ? root.warningPreferences.lastErrorMessage : ""
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.error
            Accessible.role: Accessible.AlertMessage
        }
        Repeater {
            // Rebuild controls only when their D-Bus paths change. An in-flight key
            // press belongs to the original battery, even if its slot is replaced.
            readonly property string paths: Array.from(root.chargeLimits.batteries, row => row.path).join("\n")
            model: paths.length ? paths.split("\n") : []
            delegate: ColumnLayout {
                id: limitRow
                required property string modelData
                readonly property var battery: root.chargeLimits.batteries.find(row => row.path === modelData)
                Layout.fillWidth: true
                spacing: 2
                Option {
                    controlName: "chargeLimitSwitch-" + limitRow.modelData
                    label: root.chargeLimits.batteries.length === 1 && root.chargeLimits.batteryHealth.length <= 1
                        ? qsTr("Battery charge limit")
                        : qsTr("Charge limit for %1").arg(limitRow.battery?.label ?? "")
                    detail: limitRow.battery ? root.chargeLimitDetail(limitRow.battery) : ""
                    value: limitRow.battery?.enabled === true
                    enabled: limitRow.battery?.writable === true && !limitRow.battery.busy
                    onChosen: newValue => root.chargeLimits.setEnabled(limitRow.modelData, newValue)
                }
                Label {
                    Layout.fillWidth: true
                    visible: text.length > 0
                    objectName: "chargeLimitError-" + limitRow.modelData
                    text: limitRow.battery?.errorText ?? ""
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: ShellTheme.error
                    Accessible.role: Accessible.AlertMessage
                }
            }
        }
        Heading {
            objectName: "batteryHealthHeading"
            text: qsTr("Battery health")
            visible: healthPacks.count > 0
        }
        Repeater {
            id: healthPacks
            readonly property string paths: Array.from(root.chargeLimits.batteryHealth, row => row.path).join("\n")
            model: paths.length ? paths.split("\n") : []
            delegate: ColumnLayout {
                id: pack
                required property string modelData
                readonly property var battery: root.chargeLimits.batteryHealth.find(row => row.path === modelData)
                readonly property bool hasMetrics: battery?.fullWh !== undefined
                    || battery?.designWh !== undefined || battery?.cycles !== undefined
                Layout.fillWidth: true
                spacing: 4
                Label {
                    objectName: "batteryHealthLabel-" + pack.modelData
                    Layout.fillWidth: true
                    text: pack.battery?.label ?? ""
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurface
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                GridLayout {
                    Layout.fillWidth: true
                    visible: pack.hasMetrics
                    columns: width >= 520 && pack.battery?.cycles !== undefined ? 3 : width >= 330 ? 2 : 1
                    uniformCellWidths: true
                    columnSpacing: 18
                    rowSpacing: 4
                    BatteryMetric {
                        objectName: "batteryHealthFull-" + pack.modelData
                        label: qsTr("Full-charge capacity")
                        value: root.capacityText(pack.battery?.fullWh)
                    }
                    BatteryMetric {
                        objectName: "batteryHealthDesign-" + pack.modelData
                        label: qsTr("Design capacity")
                        value: root.capacityText(pack.battery?.designWh)
                    }
                    BatteryMetric {
                        objectName: "batteryHealthCycles-" + pack.modelData
                        label: qsTr("Charge cycles")
                        visible: pack.battery?.cycles !== undefined
                        value: pack.battery?.cycles?.toLocaleString(root.locale, "f", 0) ?? ""
                    }
                }
                Label {
                    objectName: "batteryHealthUnavailable-" + pack.modelData
                    Layout.fillWidth: true
                    visible: !pack.hasMetrics
                    text: qsTr("Battery health information is unavailable.")
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
            }
        }
        Heading { text: qsTr("Power widget") }
        Option {
            controlName: "enablePowerWidget"
            label: qsTr("Enable Power widget")
            detail: qsTr("Show session and power actions on the bar or connected frame.")
            value: root.matched && root.record.enabled
            enabled: root.canEdit && root.rows.length > 0
            onChosen: newValue => root.enableRequested(root.entry.packageDigest, newValue)
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            text: !root.order ? qsTr("Waiting for component settings.")
                : !root.entry ? qsTr("The Power widget is unavailable.")
                : (root.record && !root.matched) || root.order.protectedLayout || !root.writable
                    ? qsTr("The current component configuration is read-only.")
                : !root.rows.length ? qsTr("There is no Power widget on the main bar.")
                : !root.row ? qsTr("This Power widget is no longer on the main bar. Choose another placement.") : ""
        }
        ShellButton {
            objectName: "addPowerWidget"
            text: qsTr("Add Power to the bar")
            visible: !!root.entry && !!root.order && root.rows.length === 0
            enabled: root.writable && !root.busy && !root.order?.protectedLayout
                && (!root.record || root.matched)
            onClicked: root.addRequested(root.entry.packageDigest)
        }
        ShellComboBox {
            id: placementPicker
            objectName: "powerWidgetPlacement"
            Layout.fillWidth: true
            visible: root.rows.length > 1 || (root.rows.length === 1 && !root.row)
            Accessible.name: qsTr("Power widget placement")
            model: root.rows.map(item => root.placementLabel(item))
            currentIndex: root.selectedIndex
            displayText: currentIndex < 0 ? qsTr("Choose a placement") : currentText
            onActivated: index => root.instanceRequested(root.rows[index].id)
        }
        Option {
            controlName: "showPowerInstance"
            label: qsTr("Show this widget")
            visible: !!root.row && (root.rows.length > 1 || !root.row.instanceEnabled)
            value: root.row?.instanceEnabled ?? false
            enabled: root.canEdit && root.row?.available === true
            onChosen: newValue => root.editInstance("enabled", newValue)
        }
        Heading {
            text: qsTr("Menu actions")
            visible: !!root.row
        }
        Label {
            Layout.fillWidth: true
            visible: !!root.row
            color: ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            text: qsTr("To change locking before sleep, open Lock & Login → Automatic locking.")
        }
        Repeater {
            model: root.row ? root.definitions : []
            delegate: Option {
                required property var modelData
                label: modelData.label
                detail: modelData.description || ""
                controlName: "powerSetting-" + modelData.key
                value: root.row?.settings?.[modelData.key] ?? modelData.defaultValue
                enabled: root.canEdit && root.row?.available === true
                onChosen: newValue => root.editInstance(modelData.key, newValue)
            }
        }
        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.errorText
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            color: ShellTheme.error
            Accessible.role: Accessible.AlertMessage
        }
        Item { implicitHeight: 12 }
    }
}
