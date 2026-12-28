pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

Bar {
    id: strip

    property var desktop: null
    property string mode: ShellTheme.effectiveMode
    readonly property var page: desktop?.bar ?? null
    readonly property var order: page?.previewWidgetOrder ?? page?.widgetOrder ?? null
    readonly property color accent: tone("primary")

    function tone(role: string): color {
        return desktop ? desktop.colorFor(mode, role) : ShellTheme.colorFor(mode, role);
    }

    // Layout previews must not create live widget hosts, query clients, or
    // publish sample telemetry. Only the dedicated widget demos simulate data.
    function entries(region) {
        if (order)
            return Array.from(order[region] ?? []).filter(row => row.enabled);
        if (region === "start" && page?.workspacePreviewEnabled)
            return [{id: "workspace", factory: "workspace-switcher"}];
        if (region === "center" && page?.fallbackClockVisible)
            return [{id: "clock", factory: "time"}];
        return [];
    }

    readonly property var glyphs: ({
        "active-window": "panel-top", "audio": "volume-2", "bluetooth": "bluetooth",
        "keep-awake": "sun", "keyboard-layout": "keyboard", "launcher": "layout-grid",
        "media": "music", "microphone": "mic", "network": "network",
        "night-light": "sun-moon", "notifications": "bell", "power": "power",
        "privacy-indicator": "shield-check", "scratch-pad": "square-pen",
        "system-monitor": "audio-lines", "system-tray": "ellipsis",
        "weather": "cloud", "workspace-switcher": "panels-top-left"
    })

    labelFamily: desktop?.fontFamily ?? ShellTheme.fontFamily
    labelInk: tone("onSurface")
    mutedInk: tone("onSurfaceMuted")
    barFill: tone("floating")
    frameFill: Qt.alpha(barFill, 1)
    barDivider: Qt.alpha(labelInk, mode === "light" ? 0.098 : 0.106)
    barBorder: ControlMetrics.highContrast ? labelInk : barDivider
    enabled: false
    animationsEnabled: false
    Accessible.ignored: true

    component Region: BarWidgetRegion {
        id: region
        required property string place
        widgetModel: strip.entries(place)
        verticalBar: strip.vertical
        isTray: i => region.widgetModel[i]?.factory === "system-tray"
        canShrink: i => region.canShrinkWidget(region.widgetModel[i])
        widgetDelegate: BarWidgetSlot {
            id: slot
            required property int index
            required property var modelData
            objectName: "desktopBarWidget-" + modelData.id
            height: region.height
            uprightOnSide: strip.vertical
            sourceComponent: modelData.factory === "time" ? clockCell : iconCell
            onImplicitWidthChanged: region.scheduleLayout()
            onIndexChanged: region.scheduleLayout()

            Component {
                id: clockCell
                TimeWidget {
                    vertical: strip.vertical
                    showSeconds: strip.page?.timeShowSeconds ?? ShellTime.showSeconds
                    widgetSettings: slot.modelData.settings ?? TimeWidgetSettings.legacyDefaults
                    interactive: false
                    keyboardNavigationEnabled: false
                    animationsEnabled: false
                    labelFamily: strip.labelFamily
                    labelInk: strip.labelInk
                    mutedInk: strip.mutedInk
                    dateInk: strip.accent
                    separatorInk: strip.tone("outline")
                }
            }
            Component {
                id: iconCell
                Item {
                    implicitWidth: 32
                    implicitHeight: 32
                    readonly property string kind: slot.modelData.factory
                    readonly property string themeIcon: {
                        if (!strip.desktop?.themedIcon)
                            return "";
                        if (kind === "active-window")
                            return strip.desktop.themedIcon("preferences-system", "");
                        if (kind === "system-tray")
                            return strip.desktop.themedIcon("view-more-symbolic", "");
                        return "";
                    }
                    Image {
                        id: icon
                        anchors.centerIn: parent
                        source: parent.themeIcon
                        sourceSize: Qt.size(20, 20)
                        fillMode: Image.PreserveAspectFit
                        width: 20
                        height: 20
                    }
                    ShellGlyph {
                        anchors.centerIn: parent
                        visible: icon.status !== Image.Ready
                        name: strip.glyphs[parent.kind] ?? "boxes"
                        color: parent.kind === "workspace-switcher" ? strip.accent : strip.labelInk
                        size: 19
                    }
                }
            }
        }
    }

    startComponent: Region { place: "start" }
    centerComponent: Region { place: "center" }
    endComponent: Region { place: "end" }
    auxiliaryEndComponent: order ? controlCenter : null
    Component {
        id: controlCenter
        Item {
            implicitWidth: 34
            ShellGlyph {
                anchors.centerIn: parent
                name: "sliders-horizontal"
                color: strip.labelInk
                size: 19
                rotation: strip.vertical ? -90 : 0
            }
        }
    }
}
