pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import "NetworkTraffic.js" as Traffic

ColumnLayout {
    id: root
    property bool settingsPage: false
    property bool active: visible && enabled
    property string interfaceName: ""
    property var displaySettings: ({})
    property var metrics: source
    property string overrideInterface: ""
    property bool clearPending: false
    readonly property bool live: settingsPage || displaySettings.showTraffic === true
    readonly property bool retained: settingsPage || displaySettings.showUsage === true
    readonly property bool bits: settingsPage ? units.currentIndex === 1 : displaySettings.unit === "bits"
    readonly property string selected: overrideInterface || interfaceName
    readonly property var totals: {
        let rx = 0, tx = 0, ms = 0;
        for (const r of metrics.history) { rx += r.received; tx += r.sent; ms += r.coverageMs; }
        return { received: rx, sent: tx, coverageMs: ms };
    }
    visible: live || retained
    spacing: settingsPage ? 12 : ControlMetrics.panelGap

    NetworkMetricsClient {
        id: source
        active: root.active && root.live && root.metrics === source
        historyActive: root.active && root.retained && root.metrics === source
        interfaceName: root.selected
        days: root.days
    }
    property int days: 7
    component Caption: Label {
        Layout.fillWidth: true
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
        color: ShellTheme.onSurfaceMuted
    }
    component Heading: Caption {
        color: ShellTheme.onSurface
        font.bold: true
        Accessible.role: Accessible.Heading
    }
    Heading {
        text: root.settingsPage ? qsTr("Network performance and usage") : qsTr("Network traffic")
        font.pixelSize: root.settingsPage ? SettingsMetrics.titleSize : 16
        font.weight: root.settingsPage ? SettingsMetrics.titleWeight : Font.Bold
    }
    ShellComboBox {
        objectName: "trafficInterface"
        Layout.fillWidth: true
        Accessible.name: qsTr("Measured interface")
        readonly property var names: Array.from(root.metrics.interfaces)
        model: [root.interfaceName ? qsTr("Active interface · %1").arg(root.interfaceName) : qsTr("Active interface"), ...names]
        currentIndex: root.overrideInterface ? names.indexOf(root.overrideInterface) + 1 : 0
        onActivated: index => root.overrideInterface = index > 0 ? names[index - 1] : ""
    }

    ShellComboBox {
        id: units
        objectName: "trafficRateUnits"
        visible: root.settingsPage
        Accessible.name: qsTr("Traffic rate units")
        model: [qsTr("Bytes per second"), qsTr("Bits per second")]
        currentIndex: 0
    }
    component RateLabel: Caption {
        required property bool receiving
        required property string valueText
        text: (receiving ? qsTr("↓ Receive %1") : qsTr("↑ Send %1")).arg(valueText)
        color: !receiving ? ShellTheme.onSurfaceMuted : root.settingsPage ? ShellTheme.primary : ShellTheme.accentText
    }
    Heading { visible: root.live; text: qsTr("Live traffic · last 5 minutes") }
    Caption {
        visible: root.live && !root.metrics.available
        text: root.metrics.status || qsTr("Waiting for hyprhwmon.")
    }
    RowLayout {
        Layout.fillWidth: true
        visible: root.live && root.metrics.available
        RateLabel { receiving: true; valueText: Traffic.amount(root.metrics.down, root.bits, true) }
        RateLabel { receiving: false; valueText: Traffic.amount(root.metrics.up, root.bits, true) }
    }
    NetworkTrafficChart {
        id: liveChart
        Layout.fillWidth: true
        visible: root.live && root.metrics.available
        values: root.metrics.samples
    }
    RowLayout {
        Layout.fillWidth: true
        visible: liveChart.visible
        Caption { text: qsTr("5 min ago") }
        Caption {
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Peak %1").arg(Traffic.amount(liveChart.maximum, root.bits, true))
        }
        Caption { text: qsTr("Now"); horizontalAlignment: Text.AlignRight }
    }
    Heading { visible: root.retained; text: qsTr("Recorded usage") }
    ShellComboBox {
        visible: root.retained
        objectName: "usageDays"
        Accessible.name: qsTr("Usage period")
        model: [qsTr("Today (UTC)"), qsTr("Last 7 days"), qsTr("Last 30 days")]
        currentIndex: root.days === 1 ? 0 : root.days === 7 ? 1 : 2
        onActivated: index => root.days = [1, 7, 30][index]
    }
    Caption {
        visible: root.retained && root.metrics.history.length === 0
        text: qsTr("No recorded samples for this interface and period.")
    }
    RowLayout {
        visible: root.retained && root.metrics.history.length > 0
        Layout.fillWidth: true
        RateLabel { receiving: true; valueText: Traffic.amount(root.totals.received, false, false) }
        RateLabel { receiving: false; valueText: Traffic.amount(root.totals.sent, false, false) }
    }
    NetworkTrafficChart {
        visible: root.retained && root.metrics.history.length > 0
        Layout.fillWidth: true
        daily: true
        days: root.days
        values: root.metrics.history
    }
    Caption {
        visible: root.retained && root.metrics.history.length > 0
        text: root.metrics.history.length === 0 ? "" : qsTr("Measured from %1 to %2 · %3 minutes covered. Gaps are excluded.")
            .arg(ShellTime.formatDateTime(new Date(root.metrics.history[0].firstMs), false))
            .arg(ShellTime.formatDateTime(new Date(root.metrics.history[root.metrics.history.length - 1].lastMs), false))
            .arg(Number(root.totals.coverageMs / 60000).toLocaleString(Qt.locale(), "f", root.totals.coverageMs < 60000 ? 1 : 0))
    }
    Caption {
        visible: root.settingsPage
        text: qsTr("Recording keeps daily receive and send totals for each measured interface for 30 days. Recording continues while Settings is closed.")
    }
    ShellSwitch {
        objectName: "recordUsage"
        visible: root.settingsPage
        text: qsTr("Record network usage")
        checked: root.metrics.recordingEnabled
        enabled: !root.metrics.busy
        onClicked: root.metrics.setRecording(!root.metrics.recordingEnabled)
    }
    Caption {
        visible: root.settingsPage && root.metrics.recordingEnabled && !root.metrics.recordingRunning
        text: qsTr("Recording is enabled but its user service is stopped.")
    }
    ShellButton {
        visible: root.settingsPage && root.metrics.recordingEnabled && !root.metrics.recordingRunning
        enabled: !root.metrics.busy
        text: qsTr("Start recording service")
        onClicked: root.metrics.setRecording(true)
    }
    Caption { visible: root.retained && root.metrics.error.length > 0; text: root.metrics.error; color: ShellTheme.error }
    ShellButton {
        objectName: "clearUsage"
        visible: root.settingsPage && !root.clearPending
        text: qsTr("Clear usage history…")
        onClicked: root.clearPending = true
    }
    Caption {
        visible: root.clearPending
        text: qsTr("Delete all recorded network usage for every interface?")
    }
    RowLayout {
        visible: root.clearPending
        ShellButton { text: qsTr("Cancel"); onClicked: root.clearPending = false }
        ShellButton { objectName: "confirmUsageClear"; text: qsTr("Clear history"); onClicked: { root.clearPending = false; root.metrics.clearHistory(); } }
    }
}
