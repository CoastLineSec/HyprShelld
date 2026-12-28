pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.impl
import HyprShelld.UI

// A decorative sky for the selected interval. All times are local to the
// forecast location. Missing daylight information is deliberately neutral.
Rectangle {
    id: sky
    objectName: "weatherSky"
    required property var reading
    required property var day
    required property real textWidth
    readonly property bool contrast: ControlMetrics.highContrast
    readonly property color ink: contrast ? ShellTheme.onSurface : "white"
    readonly property string condition: reading.icon || ""
    readonly property bool fog: condition === "fog" || condition === "mist"
    readonly property bool storm: condition === "storm"
    readonly property bool rain: condition === "rain" || storm || condition === "sleet"
    readonly property bool snow: condition === "snow" || condition === "sleet"
    readonly property bool cloudy: condition === "cloudy" || rain || snow || fog
    readonly property bool fair: condition === "clear" || condition === "partly-cloudy"

    function validMinute(value): bool {
        return Number.isInteger(value) && value >= 0 && value < 1440;
    }

    readonly property int time: {
        if (validMinute(reading.minutes))
            return reading.minutes;
        const match = /^([01]?[0-9]|2[0-3]):([0-5][0-9])$/.exec(reading.timeLabel ?? "");
        return match ? Number(match[1]) * 60 + Number(match[2]) : -1;
    }
    readonly property int sunrise: validMinute(day.sunrise) ? day.sunrise : -1
    readonly property int sunset: validMinute(day.sunset) ? day.sunset : -1
    readonly property bool hasCycle: time >= 0 && sunrise >= 0 && sunset >= 0 && sunrise !== sunset
    readonly property real progress: hasCycle
        ? ((time - sunrise + 1440) % 1440) / ((sunset - sunrise + 1440) % 1440) : 0.5
    readonly property string phase: {
        // A provider may omit isDay for precipitation, e.g. MET's plain rain symbol.
        if (day.polarDay || day.polarNight)
            return day.polarDay ? "day" : "night";
        if (time >= 0) {
            const toRise = sunrise < 0 ? Infinity : Math.abs(time - sunrise);
            const toSet = sunset < 0 ? Infinity : Math.abs(time - sunset);
            if (Math.min(toRise, toSet) <= 45)
                return toRise <= toSet ? "sunrise" : "sunset";
        }
        if (typeof reading.isDay === "boolean")
            return reading.isDay ? "day" : "night";
        return hasCycle ? (progress < 1 ? "day" : "night") : "unknown";
    }
    readonly property bool dusk: phase === "sunset"
    readonly property bool twilight: dusk || phase === "sunrise"
    readonly property bool night: phase === "night"
    readonly property bool neutral: phase === "unknown" || !(fair || cloudy)
    readonly property real cover: Number.isFinite(reading.clouds)
        ? Math.max(0, Math.min(1, reading.clouds / 100)) : 0.55

    color: contrast ? ShellTheme.canvas : "#283e55"
    Accessible.ignored: true
    clip: true
    transform: Scale {
        origin.x: sky.width / 2
        xScale: sky.LayoutMirroring.enabled ? -1 : 1
    }

    // The local alpha masks carry only texture and depth. Tint and light come
    // from the forecast, independently of the desktop palette.
    component Texture: Item {
        id: texture
        required property string asset
        required property color color
        property bool mirror: false
        width: parent.width
        height: parent.height

        // Keep each mask at its intrinsic size. IconImage would otherwise
        // letterbox it or load a new texture on every window resize.
        IconImage {
            id: mask
            source: visible ? Qt.resolvedUrl("sky/" + texture.asset + ".png") : ""
            color: texture.color
            mirror: texture.mirror
            smooth: true
            transform: Scale {
                xScale: texture.width / Math.max(1, mask.width)
                yScale: texture.height / Math.max(1, mask.height)
            }
        }
    }

    Item {
        id: landscape
        visible: !sky.contrast
        width: Math.max(sky.width, Math.min(sky.height * 4.5, sky.width * 1.65))
        height: sky.height
        x: (sky.width - width) * 0.8
        readonly property color zenith: sky.neutral ? "#344e67"
            : sky.night ? (sky.storm ? "#101024" : "#08152e")
            : sky.twilight ? (sky.dusk ? "#352e60" : "#365688")
            : sky.storm ? "#252340" : sky.rain ? "#25384e" : sky.fog ? "#748d9e"
            : sky.snow ? "#617e9b" : sky.cloudy ? "#436182" : "#06529f"
        readonly property color horizon: sky.neutral ? "#b1c9d4"
            : sky.night ? (sky.storm ? "#786b97" : "#39658c")
            : sky.twilight ? (sky.dusk ? "#ff9757" : "#ffe2a4")
            : sky.storm ? "#9e9eb4" : sky.rain ? "#90adb8" : sky.cloudy ? "#e2eff5" : "#d8f2fb"
        readonly property color glint: sky.night ? "#7291ba" : sky.twilight ? "#ffc691" : "#f3fcff"
        readonly property color shadow: sky.night ? "#0d162b" : sky.twilight ? "#51385c"
            : sky.storm ? "#322e4a" : "#244664"

        Rectangle {
            anchors.fill: parent
            gradient: Gradient {
                GradientStop { position: 0; color: landscape.zenith }
                GradientStop {
                    position: 0.44
                    color: sky.neutral ? "#66829a"
                        : sky.night ? (sky.storm ? "#362f56" : "#193259")
                        : sky.twilight ? (sky.dusk ? "#dc6f77" : "#f5b1ac")
                        : sky.cloudy ? Qt.tint(landscape.zenith, Qt.alpha(landscape.horizon, 0.45)) : "#4db0e8"
                }
                GradientStop { position: 0.77; color: landscape.horizon }
                GradientStop { position: 1; color: landscape.zenith }
            }
        }

        Texture {
            visible: sky.fair && sky.night
            asset: "stars"
            color: "#d2ebff"
        }
        Item {
            visible: sky.fair && !sky.neutral && !sky.night
            x: parent.width * (sky.twilight ? 0.75 : 0.69 + Math.min(1, sky.progress) * 0.16)
            y: parent.height * (sky.twilight ? 0.63
                : 0.22 + 0.34 * Math.abs(Math.min(1, sky.progress) * 2 - 1))
            Texture {
                asset: "halo"
                anchors.centerIn: parent
                width: landscape.height * 1.9
                height: width
                color: sky.twilight ? "#ffdf85" : "#fffbd6"
            }
            Rectangle {
                anchors.centerIn: parent
                width: landscape.height * 0.10
                height: width
                radius: width / 2
                color: "#ffffed"
            }
        }

        Texture {
            visible: sky.storm
            asset: "halo"
            width: parent.height * 1.7
            height: width
            x: parent.width * 0.82 - width / 2
            y: parent.height * 0.3 - height / 2
            color: "#e5d9ff"
        }
        Texture {
            visible: !sky.neutral
            asset: "stratus"
            color: sky.rain ? landscape.shadow : landscape.glint
            opacity: sky.fair ? (sky.twilight ? 0.33 : 0.18) : sky.fog ? 0.28 : 0.92
        }
        Texture {
            visible: sky.cloudy && !sky.fog && !sky.neutral
            asset: "stratus"
            color: sky.rain ? landscape.glint : landscape.shadow
            mirror: true
            opacity: 0.24 + sky.cover * 0.19
        }
        Texture {
            visible: sky.condition === "partly-cloudy" && !sky.neutral
            asset: "cumulus"
            color: sky.twilight ? "#b76772" : sky.night ? "#162238" : "#85b1d0"
            opacity: 0.56 + sky.cover * 0.44
        }
        Texture {
            visible: sky.condition === "partly-cloudy" && !sky.neutral
            asset: "sunlight"
            color: landscape.glint
        }
        Texture {
            visible: sky.storm
            asset: "lightning"
            color: "#fffaff"
        }
        Texture {
            anchors.bottom: parent.bottom
            height: parent.height * 0.48
            asset: "ridge0"
            color: landscape.shadow
            opacity: sky.fog ? 0.13 : 0.33
        }
        Texture {
            anchors.bottom: parent.bottom
            height: parent.height * 0.48
            asset: "ridge1"
            color: landscape.shadow
            opacity: sky.fog ? 0.32 : 0.60
        }
        Texture {
            asset: "mist"
            color: sky.night ? "#7894ba" : landscape.horizon
            opacity: sky.fog ? 1 : sky.rain || sky.snow ? 0.59 : 0.29
        }
        Texture {
            anchors.bottom: parent.bottom
            height: parent.height * 0.48
            asset: "ridge2"
            color: sky.snow && !sky.night ? "#60778b" : Qt.darker(landscape.shadow, 1.4)
            opacity: sky.fog ? 0.55 : 0.96
        }
        Texture {
            visible: sky.rain
            asset: "rain"
            color: "#dfedff"
            opacity: sky.storm ? 1 : 0.76
        }
        Texture {
            visible: sky.snow
            asset: "snow"
            color: "white"
        }
    }
    Rectangle {
        id: veil
        anchors.fill: parent
        visible: !sky.contrast
        readonly property color shade: sky.night ? "#071024" : sky.twilight ? "#2a1935" : "#062646"
        readonly property real stop: Math.min(1, sky.textWidth / Math.max(1, width))
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Qt.alpha(veil.shade, 0.80) }
            GradientStop { position: veil.stop; color: Qt.alpha(veil.shade, 0.68) }
            GradientStop {
                position: Math.min(1, veil.stop + 0.24)
                color: Qt.alpha(veil.shade, Math.max(0, veil.stop - 0.76) * 0.68 / 0.24)
            }
        }
    }
}
