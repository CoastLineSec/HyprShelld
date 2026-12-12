pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Shapes

Item {
    id: root

    property var battery: null
    readonly property bool present: battery?.kind === "battery" || battery?.kind === "ups"
    readonly property string deviceName: battery?.kind === "ups" ? qsTr("UPS") : qsTr("Battery")
    readonly property real percentage: Number.isFinite(battery?.percentage)
        && battery.percentage >= 0 && battery.percentage <= 100 ? battery.percentage : -1
    readonly property string levelText: percentage >= 0 ? qsTr("%1%").arg(Math.round(percentage)) : ""
    readonly property string stateText: {
        switch (battery?.state) {
        case "charging": return qsTr("Charging");
        case "discharging": return qsTr("Discharging");
        case "fully-charged": return qsTr("Fully charged");
        case "empty": return qsTr("Empty");
        case "pending-charge": return qsTr("Waiting to charge");
        case "pending-discharge": return qsTr("Waiting to discharge");
        default: return qsTr("Status unavailable");
        }
    }
    readonly property string detail: {
        const seconds = battery?.secondsRemaining;
        const state = battery?.state;
        if (!Number.isFinite(seconds) || seconds <= 0 || (state !== "charging" && state !== "discharging"))
            return stateText;
        const duration = durationText(seconds);
        const estimate = state === "charging" ? qsTr("%1 until full").arg(duration) : qsTr("%1 remaining").arg(duration);
        return qsTr("%1 · %2").arg(stateText).arg(estimate);
    }
    readonly property string description: levelText ? qsTr("%1 %2 · %3").arg(deviceName).arg(levelText).arg(detail)
        : qsTr("%1 · %2").arg(deviceName).arg(detail)

    function durationText(seconds: real): string {
        if (seconds < 60)
            return qsTr("less than a minute");
        const minutes = Math.round(seconds / 60);
        const hours = Math.floor(minutes / 60);
        if (hours === 0)
            return qsTr("%1 min").arg(minutes);
        return minutes % 60 === 0 ? qsTr("%1 h").arg(hours) : qsTr("%1 h %2 min").arg(hours).arg(minutes % 60);
    }

    implicitWidth: 26
    implicitHeight: 16
    visible: present
    Accessible.ignored: true

    Rectangle {
        id: cell
        width: 22
        height: 13
        anchors.verticalCenter: parent.verticalCenter
        radius: 3
        color: "transparent"
        border.width: 1
        border.color: ShellTheme.onSurface

        Rectangle {
            x: 2
            y: 2
            width: root.percentage > 0 ? Math.max(1, Math.round((cell.width - 4) * root.percentage / 100)) : 0
            height: cell.height - 4
            radius: 1
            color: ShellTheme.onSurface
        }
        Text {
            anchors.centerIn: parent
            visible: root.percentage < 0
            text: "?"
            font.family: ShellTheme.fontFamily
            font.pixelSize: 10
            font.bold: true
            color: ShellTheme.onSurface
            Accessible.ignored: true
        }
    }
    Rectangle {
        x: 23
        anchors.verticalCenter: parent.verticalCenter
        width: 2
        height: 5
        radius: 1
        color: ShellTheme.onSurface
    }
    Shape {
        visible: root.battery?.state === "charging"
        anchors.fill: parent
        ShapePath {
            strokeColor: ShellTheme.card
            strokeWidth: 1.4
            fillColor: ShellTheme.primary
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M21 0 L15 9 H19 L17.5 16 L26 6 H21.5 Z" }
        }
    }
}
