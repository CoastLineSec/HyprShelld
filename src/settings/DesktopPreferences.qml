pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import HyprShelld.Client

Item {
    id: root
    property var desktop: null
    property string serviceText: qsTr("Service status")
    property color serviceColor: ShellTheme.onSurfaceDisabled
    property bool modePending: false
    property string modeError: ""
    readonly property var editingGap: gapSlider.preview
    readonly property var editingDockSize: iconSlider.preview
    property bool placement: false
    signal openPage(string page)
    signal changeMode(string mode)
    readonly property bool writable: ConfigClient.available && !ConfigClient.busy
    readonly property bool frame: ConfigClient.connectedFrameEnabled
    readonly property string barEdge: frame ? ConfigClient.connectedFrameBarEdge : ConfigClient.standaloneBarEdge
    readonly property string dockEdge: frame ? ConfigClient.connectedFrameDockEdge : ConfigClient.standaloneDockEdge
    readonly property bool sameMonitor: frame || ConfigClient.standaloneDockOutput === ConfigClient.standaloneBarOutput
    readonly property color accent: (desktop?.editingColors || desktop?.localPalette) ? desktop.primary : ShellTheme.appAccent("Settings")
    readonly property var previewColors: desktop?.editingColors ? desktop.colors.draft : colors
    readonly property var colors: ConfigClient.colorsSettings
    readonly property bool customAccent: (!!previewColors.source && previewColors.source !== "preset")
        || !!previewColors.overrides?.[ShellTheme.effectiveMode]?.primary
    readonly property color activeColor: desktop?.primary ?? ShellTheme.primary
    readonly property string activeHex: ColorPalette.colorValue(activeColor).rgb
    readonly property string accentCaption: desktop?.editingColors ? qsTr("Preview · %1").arg(activeHex)
        : !customAccent ? "" : previewColors.source === "wallpaper" ? qsTr("Wallpaper · %1").arg(activeHex)
        : qsTr("Custom · %1").arg(activeHex)
    readonly property bool narrow: width < 850
    readonly property var navigation: [
        ["", "", qsTr("Desktop")], ["appearance", "palette", qsTr("Appearance")],
        ["bar", "panel-top", qsTr("Bar & dock")], ["wallpaper", "image", qsTr("Wallpaper")],
        ["displays", "monitor", qsTr("Displays")], ["windows", "panel-left", qsTr("Windows & layout")],
        ["workspaces", "layout-grid", qsTr("Workspaces")],
        ["", "", qsTr("System")], ["input", "keyboard", qsTr("Input & devices")],
        ["audio", "volume-2", qsTr("Sound")], ["network", "wifi", qsTr("Network")],
        ["lock-login", "shield-check", qsTr("Privacy & security")], ["components", "boxes", qsTr("Components")]
    ]

    function setSource(source, preset) {
        const next = JSON.parse(JSON.stringify(root.colors));
        next.source = source;
        if (preset)
            next.preset = preset;
        ConfigClient.setColors(next, ConfigClient.revisionToken);
    }
    onPlacementChanged: scroll.contentY = 0

    component Copy: Text {
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }
    component Group: SettingsSectionBackground {
        default property alias contents: rows.data
        Layout.fillWidth: true
        implicitHeight: rows.implicitHeight + 2
        ColumnLayout {
            id: rows
            anchors.fill: parent
            anchors.leftMargin: 19
            anchors.rightMargin: 19
            spacing: 0
        }
    }
    component Rule: Rectangle {
        Layout.fillWidth: true
        implicitHeight: 1
        color: ShellTheme.divider
    }
    component Preference: RowLayout {
        id: row
        required property string label
        property string caption: ""
        Layout.fillWidth: true
        Layout.minimumHeight: caption ? 62 : 46
        spacing: 12
        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 3
            Copy { Layout.fillWidth: true; text: row.label }
            Copy {
                Layout.fillWidth: true
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
                text: row.caption
                visible: !!text
                wrapMode: Text.Wrap
            }
        }
    }
    component Level: Preference {
        id: level
        readonly property var preview: slider.pressed && slider.enabled ? Math.round(slider.value) : undefined
        required property int current
        required property int maximum
        required property bool editable
        property int minimum: 0
        signal apply(int value)
        ShellSlider {
            id: slider
            Accessible.name: level.label
            Layout.preferredWidth: root.narrow ? 113 : 164
            from: level.minimum
            to: level.maximum
            value: level.current
            stepSize: 1
            snapMode: Slider.SnapAlways
            enabled: level.editable && root.writable
            onMoved: if (!pressed) level.apply(Math.round(value))
            onPressedChanged: if (!pressed && value !== level.current) level.apply(Math.round(value))
            onActiveFocusChanged: if (!activeFocus) value = Qt.binding(() => level.current)
        }
        Rectangle {
            implicitWidth: 55
            implicitHeight: 28
            radius: 8
            color: ShellTheme.canvas
            border.color: ShellTheme.divider
            Copy {
                anchors.centerIn: parent
                font.pixelSize: 13
                text: qsTr("%1 px").arg(Math.round(slider.value))
            }
        }
    }
    component Heading: Copy {
        Layout.topMargin: 5
        Layout.bottomMargin: -6
        font.pixelSize: 17
        font.weight: Font.DemiBold
    }

    Rectangle {
        id: sidebar
        height: parent.height
        width: root.narrow ? 62 : SettingsMetrics.sidebarWidth
        color: ShellTheme.sidebar
        Rectangle { anchors.right: parent.right; height: parent.height; width: 1; color: ShellTheme.divider }
        ListView {
            id: list
            anchors.fill: parent
            anchors.margins: SettingsMetrics.sidebarGutter
            anchors.bottomMargin: 54
            clip: true
            model: root.navigation
            spacing: 2
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ShellScrollBar {}
            delegate: SettingsNavigationItem {
                id: entry
                required property var modelData
                required property int index
                readonly property bool section: !modelData[0]
                objectName: "quickSettings-" + modelData[0]
                selectionAccent: root.accent
                checked: modelData[0] === (root.placement ? "bar" : "appearance")
                checkable: false
                autoExclusive: false
                leftPadding: root.narrow ? 0 : 12
                rightPadding: leftPadding
                width: ListView.view.width
                height: section ? root.narrow ? 5 : index === 0 ? 30 : 40 : SettingsMetrics.navigationHeight
                enabled: !section
                hoverEnabled: true
                Accessible.name: modelData[2]
                ToolTip.visible: root.narrow && hovered
                ToolTip.text: modelData[2]
                onClicked: {
                    if (index === 1 || index === 2) root.placement = index === 2;
                    else root.openPage(modelData[0]);
                }
                contentItem: RowLayout {
                    spacing: 11
                    Item { visible: root.narrow; Layout.fillWidth: true }
                    ShellGlyph {
                        visible: !entry.section
                        name: entry.modelData[1]
                        color: entry.checked ? entry.ink : entry.detail
                    }
                    Copy {
                        Layout.fillWidth: true
                        Layout.topMargin: entry.section ? 7 : 0
                        visible: !root.narrow
                        text: entry.modelData[2]
                        color: entry.section ? ShellTheme.onSurfaceMuted : entry.ink
                        font.pixelSize: entry.section ? 12 : 14
                        font.weight: entry.checked ? Font.DemiBold : Font.Medium
                    }
                    Item { visible: root.narrow; Layout.fillWidth: true }
                }
            }
        }
        ServiceStatusButton {
            objectName: "quickServiceStatus"
            anchors.bottom: parent.bottom
            anchors.horizontalCenter: parent.horizontalCenter
            width: parent.width - 2 * SettingsMetrics.sidebarGutter
            height: 48
            compact: root.narrow
            text: root.serviceText
            statusColor: root.serviceColor
            onClicked: root.openPage("services")
        }
    }

    Flickable {
        id: scroll
        anchors.left: sidebar.right
        anchors.right: parent.right
        height: parent.height
        contentHeight: page.implicitHeight + 60
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ShellScrollBar {}
        ColumnLayout {
            id: page
            y: SettingsMetrics.pageTop
            width: Math.min(parent.width - (root.narrow ? 36 : 2 * SettingsMetrics.pageInset), 980)
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: SettingsMetrics.sectionGap
            RowLayout {
                Layout.fillWidth: true
                Copy {
                    Layout.fillWidth: true
                    text: root.placement ? qsTr("Bar & dock") : qsTr("Appearance")
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                }
                Copy {
                    visible: !!root.desktop?.pending
                    text: qsTr("Unsaved preview")
                    color: ShellTheme.onSurfaceMuted
                }
            }
            ThemeModeSelector {
                visible: !root.placement
                Layout.fillWidth: true
                compact: true
                desktop: root.desktop
                mode: ConfigClient.appearanceMode
                effectiveMode: ShellTheme.effectiveMode
                serviceAvailable: ConfigClient.available
                busy: ConfigClient.busy || root.modePending
                errorText: root.modeError
                onModeRequested: mode => root.changeMode(mode)
            }
            Group {
                visible: !root.placement
                Preference {
                    label: qsTr("Accent color")
                    caption: root.accentCaption
                    Row {
                        spacing: root.narrow ? 7 : 11
                        Repeater {
                            id: swatches
                            // Keep delegates in place as the draft changes, including
                            // a custom seed that happens to match a preset exactly.
                            model: Array.from(ColorPalette.presets).concat([{ id: "custom" }])
                            delegate: SettingsChoiceButton {
                                id: swatch
                                required property var modelData
                                readonly property bool custom: modelData.id === "custom"
                                readonly property color shade: custom ? root.activeColor : modelData[ShellTheme.effectiveMode]
                                objectName: custom ? "desktopCustomAccent" : "desktopAccent-" + modelData.id
                                group: swatches
                                checked: custom ? root.customAccent
                                    : !root.customAccent && (root.previewColors.preset || "hsd") === modelData.id
                                visible: !custom || root.customAccent
                                implicitWidth: 21
                                implicitHeight: 21
                                padding: 0
                                text: custom ? qsTr("Active color %1").arg(root.activeHex) : modelData.label
                                description: checked && root.accentCaption ? root.accentCaption
                                    : custom ? qsTr("Open Colors") : qsTr("Apply this preset")
                                enabled: custom || (root.writable && ConfigClient.colorsSupported)
                                onClicked: {
                                    if (custom) root.openPage("colors");
                                    else if (!checked) root.setSource("preset", modelData.id);
                                }
                                background: Rectangle {
                                    radius: width / 2
                                    color: swatch.shade
                                    border.width: ControlMetrics.highContrast ? 1 : 0
                                    border.color: ShellTheme.onSurface
                                    Rectangle {
                                        anchors.fill: parent
                                        anchors.margins: -4
                                        radius: width / 2
                                        visible: swatch.checked || swatch.visualFocus
                                        color: "transparent"
                                        border.width: swatch.visualFocus ? ControlMetrics.focusWidth : 2
                                        border.color: swatch.visualFocus || ControlMetrics.highContrast
                                            ? ControlMetrics.focusColor : swatch.shade
                                    }
                                }
                                contentItem: ShellGlyph {
                                    visible: swatch.checked
                                    name: "check"
                                    color: root.desktop?.colorFor(ShellTheme.effectiveMode, "onPrimary")
                                        ?? ShellTheme.primaryForeground
                                }
                            }
                        }
                    }
                }
                Rule {}
                Preference {
                    label: qsTr("Match wallpaper colors")
                    ShellSwitch {
                        Accessible.name: parent.label
                        enabled: root.writable && ConfigClient.colorsSupported
                        checked: root.colors.source === "wallpaper"
                        onClicked: root.setSource(checked ? "wallpaper" : "preset", "")
                    }
                }
            }
            DesktopMiniature {
                visible: root.placement
                Layout.fillWidth: true
                objectName: "desktopLayoutMiniature"
                desktop: root.desktop
                implicitHeight: Math.max(144, Math.min(300, width / Math.max(0.1, ratio)))
                layoutPreview: true
            }
            Heading { text: root.placement ? qsTr("Desktop") : qsTr("Windows & panels") }
            Group {
                Preference {
                    label: qsTr("Connected frame")
                    caption: qsTr("Join the bar, dock and open panels along the screen edge.")
                    ShellSwitch {
                        Accessible.name: parent.label
                        checked: root.frame
                        enabled: root.writable && ConfigClient.connectedFrameSupported
                        onClicked: ConfigClient.setConnectedFrameEnabled(checked)
                    }
                }
                Rule {}
                Preference {
                    visible: root.placement
                    label: qsTr("Bar position")
                    Row {
                        Repeater {
                            model: ["top", "bottom", "left", "right"]
                            delegate: ShellAction {
                                required property string modelData
                                required property int index
                                text: [qsTr("Top"), qsTr("Bottom"), qsTr("Left"), qsTr("Right")][index]
                                checked: root.barEdge === modelData
                                enabled: root.writable && (root.frame ? ConfigClient.connectedFrameBarEdgeSupported
                                    : ConfigClient.standaloneBarEdgeSupported)
                                    && !(ConfigClient.dockEnabled && root.sameMonitor && root.dockEdge === modelData)
                                onClicked: root.frame ? ConfigClient.setConnectedFrameBarEdge(modelData)
                                                      : ConfigClient.setStandaloneBarEdge(modelData)
                            }
                        }
                    }
                }
                Level {
                    visible: !root.placement
                    id: gapSlider
                    label: qsTr("Window gaps")
                    current: ConfigClient.shellInnerSpacing
                    maximum: ConfigClient.maximumShellSpacing
                    editable: ConfigClient.syncHyprlandWindowSpacing
                    onApply: value => ConfigClient.setSharedSpacing(value, ConfigClient.shellOuterSpacing, true)
                }
                Rule { visible: !root.placement }
                Preference {
                    visible: !root.placement
                    label: qsTr("Fluid controls")
                    caption: qsTr("Use soft highlights and rounded controls across the desktop.")
                    ShellSwitch {
                        id: fluid
                        property string previous: "simple"
                        Accessible.name: parent.label
                        enabled: root.writable && ConfigClient.controlStyleSupported
                        checked: ShellTheme.controlStyle === "fluid"
                        onClicked: {
                            if (checked) previous = ShellTheme.controlStyle;
                            ConfigClient.setControlStyle(checked ? "fluid" : previous);
                        }
                    }
                }
            }
            Heading { visible: root.placement; text: qsTr("Dock") }
            Group {
                visible: root.placement
                Level {
                    id: iconSlider
                    label: qsTr("Icon size")
                    current: ConfigClient.dockIconSize
                    minimum: ConfigClient.minimumDockIconSize
                    maximum: ConfigClient.maximumDockIconSize
                    editable: ConfigClient.dockIconSizeSupported
                    onApply: value => ConfigClient.setDockIconSize(value)
                }
                Rule {}
                Preference {
                    label: qsTr("Hide automatically")
                    ShellSwitch {
                        Accessible.name: parent.label
                        checked: ConfigClient.dockVisibilityMode === "auto-hide"
                        enabled: root.writable && ConfigClient.dockVisibilityModeSupported
                        onClicked: ConfigClient.setDockVisibilityMode(checked ? "auto-hide" : "always")
                    }
                }
            }
            Copy {
                visible: text.length > 0
                Layout.fillWidth: true
                wrapMode: Text.Wrap
                color: ShellTheme.error
                text: ConfigClient.lastErrorMessage
            }
            Flow {
                Layout.fillWidth: true
                Layout.topMargin: 10
                spacing: 6
                ShellAction {
                    objectName: "quickAdvanced"
                    glyph: "sliders-horizontal"
                    text: root.placement ? qsTr("Bar settings") : qsTr("All appearance settings")
                    onClicked: root.openPage(root.placement ? "bar" : "appearance")
                }
                ShellAction {
                    objectName: "quickSecondary"
                    glyph: root.placement ? "panel-bottom" : "palette"
                    text: root.placement ? qsTr("Dock settings") : qsTr("Colors")
                    onClicked: root.openPage(root.placement ? "dock" : "colors")
                }
                ShellAction {
                    objectName: "quickFrame"
                    visible: root.placement
                    glyph: "square"
                    text: qsTr("Frame settings")
                    onClicked: root.openPage("frame")
                }
            }
        }
    }
}
