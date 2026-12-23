pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: alerts
    objectName: "weatherAlerts"
    required property var weather
    readonly property var feed: weather.state.alerts ?? ({})
    readonly property bool supported: feed.supported === true
    readonly property bool watching: feed.enabled === true
    readonly property bool unavailable: watching && (feed.stale || !!feed.error || !feed.updated || !weather.available)
    readonly property var entries: watching ? feed.items ?? [] : []
    property string expandedId: ""
    spacing: 12

    function stamp(seconds): string {
        if (!Number.isFinite(seconds) || seconds <= 0)
            return WeatherFormat.unknown;
        return ShellTime.formatDateTime(new Date(seconds * 1000), false, true);
    }

    function officialUrl(link): bool {
        return typeof link === "string" && /^https:\/\/(?:api|www)\.weather\.gov\/[A-Za-z0-9._~%:/=-]+$/.test(link);
    }

    component Copy: Label {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
        visible: text.length > 0
    }

    component Heading: Copy {
        font.pixelSize: 17
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }

    ShellSectionBackground {
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: settings.implicitHeight + 28
        ColumnLayout {
            id: settings
            anchors.fill: parent
            anchors.margins: 14
            spacing: 8
            RowLayout {
                Layout.fillWidth: true
                Heading {
                    id: watchTitle
                    text: qsTr("National Weather Service alerts")
                }
                ShellSwitch {
                    objectName: "weatherWatch"
                    visible: alerts.supported || alerts.watching
                    enabled: alerts.weather.available
                    checked: alerts.watching
                    Accessible.name: watchTitle.text
                    onToggled: {
                        alerts.weather.watchAlerts(checked, false);
                        checked = Qt.binding(() => alerts.watching);
                    }
                }
            }
            Copy {
                objectName: "weatherAlertDisclosure"
                text: alerts.supported || alerts.watching
                    ? qsTr("When enabled, Weather sends coordinates for this saved place to the US National Weather Service to check for alerts, including while you view other places.")
                    : qsTr("National Weather Service alerts are unavailable for this place.")
            }
            RowLayout {
                visible: alerts.watching
                Layout.fillWidth: true
                Copy {
                    id: notifyTitle
                    text: qsTr("Notify me of new or updated alerts")
                }
                ShellSwitch {
                    objectName: "weatherAlertNotifications"
                    enabled: alerts.weather.available
                    checked: alerts.feed.notify === true
                    Accessible.name: notifyTitle.text
                    onToggled: {
                        alerts.weather.watchAlerts(true, checked);
                        checked = Qt.binding(() => alerts.feed.notify === true);
                    }
                }
            }
            Copy {
                objectName: "weatherAlertStatus"
                font.weight: Font.DemiBold
                color: alerts.unavailable ? ShellTheme.error : ShellTheme.onSurface
                text: {
                    if (!alerts.watching)
                        return "";
                    if (alerts.feed.busy && !alerts.feed.updated && !alerts.feed.error)
                        return qsTr("Checking for alerts…");
                    if (alerts.unavailable)
                        return alerts.entries.length ? qsTr("Alerts unavailable. Showing saved notices.")
                            : qsTr("Alerts unavailable.");
                    return alerts.entries.length ? qsTr("Active alerts (%1)").arg(alerts.entries.length)
                        : qsTr("No active alerts reported.");
                }
            }
            Copy {
                text: [alerts.feed.error, alerts.feed.notificationError].filter(Boolean).join("\n")
                color: ShellTheme.error
            }
            Copy {
                text: alerts.watching && alerts.feed.updated
                    ? qsTr("Last checked %1. Times use your computer’s time zone.").arg(alerts.stamp(alerts.feed.updated))
                    : ""
            }
            Copy { text: qsTr("Warnings can be delayed. Follow official local emergency channels.") }
            ShellToolButton {
                text: qsTr("National Weather Service ↗")
                onClicked: Qt.openUrlExternally("https://www.weather.gov/")
            }
        }
    }

    Repeater {
        model: alerts.entries
        delegate: ShellSectionBackground {
            id: card
            required property var modelData
            required property int index
            readonly property bool expanded: alerts.expandedId === modelData.id
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: details.implicitHeight + 28
            ColumnLayout {
                id: details
                anchors.fill: parent
                anchors.margins: 14
                spacing: 9
                Heading {
                    objectName: "weatherAlertEvent" + card.index
                    text: [card.modelData.event, card.modelData.severity].filter(Boolean).join("  ·  ")
                    color: ["Severe", "Extreme"].includes(card.modelData.severity) ? ShellTheme.error : ShellTheme.onSurface
                }
                Copy { text: card.modelData.headline || "" }
                Copy { text: card.modelData.sender || "" }
                Copy {
                    text: qsTr("Issued %1  ·  Bulletin expires %2").arg(alerts.stamp(card.modelData.sent))
                        .arg(alerts.stamp(card.modelData.expires))
                }
                Copy {
                    text: card.modelData.ends > 0
                        ? qsTr("Starts %1  ·  Ends %2").arg(alerts.stamp(card.modelData.onset))
                            .arg(alerts.stamp(card.modelData.ends))
                        : qsTr("Starts %1").arg(alerts.stamp(card.modelData.onset))
                }
                ShellButton {
                    objectName: "weatherReadAlert" + card.index
                    text: card.expanded ? qsTr("Hide details") : qsTr("Read full alert")
                    Accessible.name: text + ", " + card.modelData.event
                    Accessible.expandable: true
                    Accessible.expanded: card.expanded
                    onClicked: alerts.expandedId = card.expanded ? "" : card.modelData.id
                }
                ColumnLayout {
                    visible: card.expanded
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 10
                    Copy { text: card.modelData.area || "" }
                    Copy {
                        objectName: "weatherAlertInstructions" + card.index
                        text: card.modelData.instruction || ""
                        font.weight: Font.DemiBold
                    }
                    Copy {
                        objectName: "weatherAlertDescription" + card.index
                        text: card.modelData.description || ""
                    }
                    ShellToolButton {
                        objectName: "weatherAlertLink" + card.index
                        visible: alerts.officialUrl(card.modelData.link)
                        text: qsTr("Official alert data (JSON) ↗")
                        onClicked: {
                            if (alerts.officialUrl(card.modelData.link))
                                Qt.openUrlExternally(card.modelData.link);
                        }
                    }
                }
            }
        }
    }
}
