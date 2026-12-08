pragma Singleton

import QtQuick

QtObject {
    id: root

    // Clients are injected by application roots; the UI module has no transport.
    property var preferenceProvider: null
    // A fresh Config1 client has placeholder values until its first snapshot.
    // Keep cached formatting through an outage; older injected providers and
    // available legacy services retain their established fallback behavior.
    readonly property bool preferencesReady: !root.preferenceProvider
        || typeof root.preferenceProvider.timePreferencesReady !== "boolean"
        || root.preferenceProvider.timePreferencesReady
        || root.preferenceProvider.available === true
    readonly property string hourCycle: root.formatter.hourCycle
    readonly property string localeName: root.formatter.localeName
    readonly property bool leadingZero: root.formatter.leadingZero
    readonly property bool showPeriod: root.formatter.showPeriod
    readonly property bool showSeconds: root.preferenceProvider
        && typeof root.preferenceProvider.timeShowSeconds === "boolean"
            ? root.preferenceProvider.timeShowSeconds : false
    readonly property TimeFormatter formatter: TimeFormatter {
        hourCycle: root.preferenceProvider
            ? root.preferenceProvider.timeHourCycle : defaults.hourCycle
        localeName: root.preferenceProvider
            ? root.preferenceProvider.timeLocale : ""
        leadingZero: root.preferenceProvider
            && typeof root.preferenceProvider.timeLeadingZero === "boolean"
                ? root.preferenceProvider.timeLeadingZero : false
        showPeriod: root.preferenceProvider
            && typeof root.preferenceProvider.timeShowPeriod === "boolean"
                ? root.preferenceProvider.timeShowPeriod : true
    }
    readonly property TimeFormatter defaults: TimeFormatter {}

    // Reading the formatter revision explicitly keeps QML bindings reactive
    // when a native formatting method is used with an otherwise constant date.
    function formatTime(value, showSeconds = root.showSeconds) {
        if (!root.preferencesReady || root.formatter.revision < 0)
            return ""
        return root.formatter.formatTime(value, showSeconds)
    }

    function formatDate(value, style, customFormat = "") {
        if (!root.preferencesReady || root.formatter.revision < 0)
            return ""
        return root.formatter.formatDate(value, style, customFormat)
    }

    function stackedDate(value) {
        if (!root.preferencesReady || root.formatter.revision < 0)
            return ""
        return root.formatter.stackedDate(value)
    }

    function formatAccessibleTime(value, showSeconds = root.showSeconds) {
        if (!root.preferencesReady || root.formatter.revision < 0)
            return ""
        return root.formatter.formatAccessibleTime(value, showSeconds)
    }

    function formatMinutes(value) {
        if (root.formatter.revision < 0)
            return ""
        return root.formatter.formatMinutes(value)
    }

    function formatDateTime(value, showSeconds = true, includeZone = false) {
        if (root.formatter.revision < 0)
            return ""
        return root.formatter.formatDateTime(value, showSeconds, includeZone)
    }
}
