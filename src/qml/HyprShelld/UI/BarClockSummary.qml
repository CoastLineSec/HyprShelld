pragma ComponentBehavior: Bound

import QtQuick

QtObject {
    id: root

    required property var service
    required property date now
    property var subscription: null
    readonly property var snapshot: service?.available ? service.state : ({})
    readonly property var timers: snapshot.timers ?? []
    readonly property var session: ["running", "paused", "finished"].includes(snapshot.focus?.status)
        ? snapshot.focus : null
    readonly property var countdowns: session ? [session, ...timers] : timers
    readonly property var nearest: {
        let next = null;
        // All remaining times share the same service sample, so the order
        // cannot change between snapshots.
        for (const entry of countdowns) {
            if (entry.status === "running" && (!next || entry.remainingMs < next.remainingMs))
                next = entry;
        }
        return next;
    }
    readonly property string countdown: nearest ? duration(nearest) : ""
    readonly property var alarms: snapshot.alarms ?? []
    readonly property var alerts: alarms.filter(alarm => alarm.ringing || alarm.snoozed)
    readonly property var nextAlarm: {
        let next = null;
        for (const alarm of alarms) {
            if (alarm.enabled && !alarm.ringing && alarm.nextMs > 0 && (!next || alarm.nextMs < next.nextMs))
                next = alarm;
        }
        return next;
    }
    readonly property string alarmText: {
        if (!nextAlarm)
            return "";
        const date = new Date(nextAlarm.nextMs);
        const day = date.toLocaleDateString(Qt.locale(ShellTime.localeName), "ddd");
        return qsTr("Next alarm %1 · %2").arg(day).arg(ShellTime.formatTime(date, false));
    }
    // Keep personal alarm and timer labels off the bar and its tooltip.
    readonly property string description: [
        alerts.some(alarm => alarm.ringing) ? qsTr("Alarm ringing") : "",
        nearest ? qsTr("%1 · %2").arg(kind(nearest)).arg(countdown) : "",
        alarmText
    ].filter(line => line.length).join("\n")

    function kind(entry) {
        return !entry.phase ? qsTr("Timer") : entry.phase === "break" ? qsTr("Break") : qsTr("Focus");
    }
    function duration(entry) {
        const seconds = Math.ceil(Math.max(0, service?.remaining(entry, now.getTime()) ?? 0) / 1000);
        const parts = [Math.floor(seconds / 60) % 60, seconds % 60];
        if (seconds >= 3600)
            parts.unshift(Math.floor(seconds / 3600));
        return parts.map(part => ShellTime.formatter.localizedNumber(part, 2)).join(":");
    }
    function follow(next) {
        if (subscription === next)
            return;
        subscription?.unsubscribeBar();
        subscription = next;
        subscription?.subscribeBar();
    }
    onServiceChanged: follow(service)
    Component.onCompleted: follow(service)
    Component.onDestruction: follow(null)
}
