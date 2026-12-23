pragma Singleton

import QtQuick

QtObject {
    readonly property string unknown: "—"
    // The Settings previews are intentionally independent of weatherd and saved places.
    readonly property var sample: ({
        configured: true, units: "metric",
        current: { temp: 21, feels: 19, icon: "partly-cloudy", isDay: true }
    })

    function forecastFor(state, placeId) {
        if (!placeId || state.place?.id === placeId)
            return state;
        // Never substitute another city's forecast for a removed or pending pin.
        const place = state.places?.find(row => row.id === placeId);
        if (!place)
            return {missingPlace: true};
        const pinned = state.pinned?.[placeId];
        if (pinned?.place?.id === placeId)
            return pinned;
        return {configured: true, place, provider: state.provider, units: state.units,
            paused: state.paused, busy: true};
    }

    function temperature(value, units, suffix = false) {
        if (!Number.isFinite(value))
            return unknown;
        const imperial = units === "imperial";
        const degrees = Math.round(imperial ? value * 9 / 5 + 32 : value);
        return (degrees || 0).toLocaleString(Qt.locale(), "f", 0) + "°" + (suffix ? imperial ? "F" : "C" : "");
    }

    function wind(value, units) {
        if (!Number.isFinite(value))
            return unknown;
        if (units === "imperial" || units === "mph")
            return qsTr("%1 mph").arg(Math.round(value / 1.609344));
        if (units === "m/s")
            return qsTr("%1 m/s").arg((value / 3.6).toLocaleString(Qt.locale(), "f", 1));
        if (units === "knots")
            return qsTr("%1 kn").arg(Math.round(value / 1.852));
        return qsTr("%1 km/h").arg(Math.round(value));
    }

    function direction(value) {
        if (!Number.isFinite(value) || value < 0 || value > 360)
            return unknown;
        const names = [qsTr("N"), qsTr("NNE"), qsTr("NE"), qsTr("ENE"),
                       qsTr("E"), qsTr("ESE"), qsTr("SE"), qsTr("SSE"),
                       qsTr("S"), qsTr("SSW"), qsTr("SW"), qsTr("WSW"),
                       qsTr("W"), qsTr("WNW"), qsTr("NW"), qsTr("NNW")];
        return names[Math.round(value / 22.5) % 16];
    }

    function distance(value, units) {
        if (!Number.isFinite(value))
            return unknown;
        return units === "imperial"
            ? qsTr("%1 mi").arg((value / 1.609344).toLocaleString(Qt.locale(), "f", 1))
            : qsTr("%1 km").arg(value.toLocaleString(Qt.locale(), "f", 1));
    }

    function precipitation(value, units) {
        if (!Number.isFinite(value))
            return unknown;
        return units === "imperial"
            ? qsTr("%1 in").arg((value / 25.4).toLocaleString(Qt.locale(), "f", 2))
            : qsTr("%1 mm").arg(value.toLocaleString(Qt.locale(), "f", 1));
    }

    function pressure(value, units) {
        if (!Number.isFinite(value))
            return unknown;
        return units === "imperial"
            ? qsTr("%1 inHg").arg((value / 33.86388667).toLocaleString(Qt.locale(), "f", 2))
            : qsTr("%1 hPa").arg(Math.round(value));
    }

    function percent(value) {
        return Number.isFinite(value) ? qsTr("%1%").arg(Math.round(value)) : unknown;
    }

    function condition(reading) {
        return reading?.condition || qsTr("Conditions unavailable");
    }

    function source(provider) {
        return provider === "met" ? "MET Norway" : provider === "openmeteo" ? "Open-Meteo" : unknown;
    }

    function hour(reading) {
        // Use the city's civil time, even while the computer is in another zone.
        if (Number.isInteger(reading?.minutes) && reading.minutes >= 0 && reading.minutes < 1440)
            return ShellTime.formatMinutes(reading.minutes);
        const label = reading?.timeLabel;
        const clock = /^([01]?[0-9]|2[0-3]):([0-5][0-9])$/.exec(label ?? "");
        return clock ? ShellTime.formatMinutes(Number(clock[1]) * 60 + Number(clock[2])) : label || unknown;
    }

    function date(day) {
        const parts = /^(\d{4})-(\d{2})-(\d{2})$/.exec(day?.date ?? "");
        if (!parts)
            return unknown;
        const noon = new Date(Number(parts[1]), Number(parts[2]) - 1, Number(parts[3]), 12);
        return noon.toLocaleDateString(Qt.locale(ShellTime.localeName || Qt.locale().name), "ddd d MMM");
    }
}
