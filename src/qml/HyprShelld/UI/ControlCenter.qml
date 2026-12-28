pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "BluetoothSelection.js" as Selection

FocusScope {
    id: root

    required property bool foreground
    required property var preferences
    required property var network
    required property var bluetooth
    required property var audio
    required property var backlight
    required property var notifications
    required property string windowLayout

    signal settingsRequested(string route, string section)
    signal powerRequested()
    signal notificationsRequested()

    readonly property bool connected: ["wifi", "ethernet", "other"].includes(network?.kind)
    readonly property var adapter: Selection.findAdapter(bluetooth?.adapters ?? [], preferences.preferredBluetoothAdapter)
    readonly property bool powered: !!bluetooth?.available && !!adapter?.powerKnown && !!adapter.powered && !adapter.blocked
    readonly property var paired: powered && bluetooth.readoutAdapter === adapter.address ? bluetooth.connectedDevices ?? [] : []
    readonly property bool nightAvailable: preferences.nightLightRoutineSupported && preferences.hyprsunsetAvailable
    readonly property bool nightEnabled: nightAvailable && preferences.nightLightEnabled && preferences.nightLightOverride !== "pause"
    readonly property bool editable: preferences.available && !preferences.busy
    readonly property bool automatic: preferences.appearanceMode === "automatic"
    readonly property bool canShowAlerts: foreground && notifications.available
    readonly property int activeAlerts: canShowAlerts ? notifications.activeCount : 0

    implicitWidth: 406
    implicitHeight: 568
    enabled: foreground
    focus: true
    clip: true

    component Caption: Label {
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.pixelSize: 14
        textFormat: Text.PlainText
        elide: Text.ElideRight
    }

    component Rule: Rectangle {
        Layout.fillWidth: true
        Layout.topMargin: 11
        Layout.bottomMargin: 9
        implicitHeight: 1
        color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.divider
    }

    component Tile: AbstractButton {
        id: tile

        required property string glyph
        required property string status
        required property bool highlighted
        required property string route
        property string section: ""

        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredWidth: 1
        implicitHeight: ControlMetrics.precise ? 57 : 64
        padding: 10
        hoverEnabled: true
        Accessible.name: text
        Accessible.description: status
        onClicked: root.settingsRequested(route, section)
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()

        background: Rectangle {
            color: tile.down ? ShellTheme.surfacePressed : tile.hovered ? ShellTheme.surfaceHover
                : ShellTheme.isLight ? ShellTheme.canvas : ShellTheme.soft
            radius: ControlMetrics.structured ? 5 : 12
            border.width: tile.visualFocus ? ControlMetrics.focusWidth : 1
            border.color: tile.visualFocus ? ControlMetrics.focusColor
                : ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.divider
        }
        contentItem: RowLayout {
            spacing: 8
            Rectangle {
                implicitWidth: 32
                implicitHeight: 32
                radius: ControlMetrics.structured ? 6 : 12
                color: tile.highlighted ? ShellTheme.selection(ShellTheme.primary) : ShellTheme.well
                ShellGlyph {
                    anchors.centerIn: parent
                    name: tile.glyph
                    size: 19
                    color: tile.highlighted ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                spacing: 2
                Caption {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: tile.text
                    font.weight: Font.DemiBold
                }
                Caption {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: tile.status
                    font.pixelSize: 13
                    color: ShellTheme.onSurfaceMuted
                }
            }
            ShellGlyph {
                name: tile.mirrored ? "chevron-left" : "chevron-right"
                size: 14
                color: ShellTheme.onSurfaceMuted
            }
        }
    }

    component Level: RowLayout {
        id: row
        required property bool brightness

        readonly property var device: brightness ? root.backlight : root.audio
        readonly property bool available: !!device?.available
        readonly property int reported: !available ? 0 : brightness ? device.percent : device.volume
        readonly property var revision: brightness ? device.deviceRevision : device.selectedDevice
        readonly property bool adjustable: available && (brightness ? !device.busy : !device.devicePending)
        readonly property bool muted: !brightness && !!device.muted

        Layout.fillWidth: true
        spacing: 8
        ShellAction {
            objectName: row.brightness ? "controlDisplaySettings" : "controlMute"
            glyph: row.brightness ? "sun" : row.muted ? "volume-x" : "volume-2"
            hint: row.brightness ? qsTr("Display settings") : row.muted ? qsTr("Unmute") : qsTr("Mute")
            enabled: row.brightness || row.adjustable
            glyphSize: 18
            onClicked: row.brightness ? root.settingsRequested("settings.displays.brightness", "brightness") : root.audio.toggleMute()
        }
        ShellSlider {
            id: slider
            objectName: row.brightness ? "controlBrightness" : "controlVolume"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: 38
            from: 0
            to: row.brightness ? 100 : root.audio.maximumVolume ?? 100
            stepSize: row.brightness && row.available ? row.device.stepPercent : 1
            live: false
            enabled: row.adjustable
            Accessible.name: row.brightness ? qsTr("Display brightness") : qsTr("Output volume")
            Accessible.description: amount.text
            property var pressedRevision
            onPressedChanged: if (pressed) pressedRevision = row.revision
            Binding {
                target: slider
                property: "value"
                value: Math.min(row.reported, slider.to)
            }
            // A drag must never change an output which replaced the one
            // selected at press time. Commit only after release.
            onValueChanged: {
                const confirmed = Math.min(row.reported, to);
                if (value === confirmed)
                    return;
                const level = Math.round(value);
                if (visible && enabled && level !== confirmed && (!pressed || pressedRevision === row.revision)) {
                    if (row.brightness)
                        row.device.setPercent(level);
                    else
                        row.device.setVolume(level);
                }
                value = Math.min(row.reported, to);
            }
        }
        Caption {
            id: amount
            Layout.preferredWidth: 43
            horizontalAlignment: Text.AlignRight
            text: !row.available ? "—" : qsTr("%1%").arg(slider.pressed
                ? Math.round(slider.valueAt(slider.position)) : row.reported)
            font.pixelSize: 12
            font.features: ({"tnum": 1})
            color: row.reported > 100 ? ShellTheme.warning : ShellTheme.onSurfaceMuted
        }
    }

    component Mode: RowLayout {
        id: mode
        required property bool frame

        Layout.fillWidth: true
        spacing: 12
        Layout.leftMargin: 6
        ShellGlyph { name: mode.frame ? "panel-top" : "moon"; size: 17 }
        Caption {
            id: name
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: mode.frame ? qsTr("Connected frame") : qsTr("Dark mode")
        }
        ShellAction {
            visible: !mode.frame && root.automatic
            text: qsTr("Automatic")
            glyph: "chevron-right"
            hint: qsTr("Manage scheduled appearance")
            onClicked: root.settingsRequested("settings.appearance", "")
        }
        ShellSwitch {
            id: control
            objectName: mode.frame ? "controlFrame" : "controlDark"
            visible: mode.frame || !root.automatic
            enabled: root.editable && (!mode.frame || root.preferences.connectedFrameSupported)
            Accessible.name: name.text
            Binding {
                target: control
                property: "checked"
                value: mode.frame ? root.preferences.connectedFrameEnabled : !ShellTheme.isLight
            }
            onClicked: {
                if (mode.frame)
                    root.preferences.setConnectedFrameEnabled(checked);
                else
                    root.preferences.setAppearanceMode(checked ? "dark" : "light");
                checked = mode.frame ? root.preferences.connectedFrameEnabled : !ShellTheme.isLight;
            }
        }
    }

    ShellScrollView {
        id: scroll
        anchors.fill: parent
        anchors.margins: root.width < 350 ? 12 : 20
        anchors.topMargin: 15
        contentWidth: availableWidth
        revealFocus: true
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 1
            RowLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 14
                spacing: 8
                Caption {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: qsTr("Control Center")
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                ShellAction {
                    glyph: "settings"
                    hint: qsTr("Settings")
                    glyphSize: 20
                    focus: true
                    onClicked: root.settingsRequested("settings.home", "")
                }
                ShellAction {
                    glyph: "power"
                    hint: qsTr("Power")
                    glyphSize: 20
                    onClicked: root.powerRequested()
                }
            }
            GridLayout {
                Layout.fillWidth: true
                Layout.bottomMargin: 17
                columns: scroll.availableWidth < 312 ? 1 : 2
                columnSpacing: 10
                rowSpacing: 10
                Tile {
                    objectName: "controlNetwork"
                    text: root.network?.kind === "wifi" ? qsTr("Wi-Fi") : qsTr("Network")
                    glyph: "wifi"
                    highlighted: root.connected
                    status: !root.connected ? root.network?.kind === "disconnected" ? qsTr("Offline") : qsTr("Unavailable")
                        : root.network.connectionName || (root.network.kind === "ethernet" ? qsTr("Ethernet") : qsTr("Connected"))
                    route: "settings.network"
                }
                Tile {
                    objectName: "controlBluetooth"
                    text: qsTr("Bluetooth")
                    glyph: "bluetooth"
                    highlighted: root.powered
                    status: !root.adapter ? qsTr("Unavailable") : !root.powered ? qsTr("Off")
                        : root.paired.length === 1 ? Selection.label(root.paired[0], root.paired)
                        : root.paired.length > 1 ? qsTr("%1 connected").arg(root.paired.length) : qsTr("On")
                    route: "settings.bluetooth"
                }
                Tile {
                    objectName: "controlNightLight"
                    text: qsTr("Night Light")
                    glyph: "moon"
                    highlighted: root.nightEnabled
                    status: !root.nightAvailable ? qsTr("Unavailable") : root.nightEnabled ? qsTr("On") : qsTr("Off")
                    route: "settings.appearance.night-light"
                    section: "night-light"
                }
                Tile {
                    objectName: "controlLayout"
                    text: qsTr("Layout")
                    glyph: "columns-2"
                    highlighted: !!root.windowLayout
                    status: root.windowLayout ? root.windowLayout.charAt(0).toLocaleUpperCase() + root.windowLayout.slice(1)
                        : qsTr("Settings")
                    route: "settings.windows"
                }
            }
            Level { brightness: true }
            Caption {
                visible: !!text
                Layout.fillWidth: true
                text: root.backlight?.errorText || ""
                color: ShellTheme.error
                wrapMode: Text.Wrap
                Accessible.role: Accessible.AlertMessage
            }
            Level { brightness: false }
            Rule {}
            Mode { frame: false }
            Mode { frame: true }
            Rule {}

            AbstractButton {
                id: alerts
                objectName: "controlNotifications"
                Layout.fillWidth: true
                Layout.topMargin: 7
                Layout.minimumWidth: 0
                implicitHeight: 94
                padding: 4
                hoverEnabled: true
                enabled: root.canShowAlerts
                Accessible.name: qsTr("Open notifications")
                onClicked: root.notificationsRequested()
                Keys.onReturnPressed: click()
                Keys.onEnterPressed: click()
                background: Rectangle {
                    color: alerts.hovered ? ShellTheme.surfaceHover : "transparent"
                    radius: 10
                    border.width: alerts.visualFocus ? ControlMetrics.focusWidth : 0
                    border.color: ControlMetrics.focusColor
                }
                contentItem: Item {
                    Caption {
                        visible: !root.activeAlerts
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        horizontalAlignment: Text.AlignHCenter
                        color: ShellTheme.onSurfaceMuted
                        text: root.canShowAlerts ? qsTr("No notifications") : qsTr("Notifications unavailable")
                    }
                    ListView {
                        anchors.fill: parent
                        interactive: false
                        clip: true
                        model: root.activeAlerts ? root.notifications : null
                        delegate: RowLayout {
                            id: notice
                            required property string entryAppName
                            required property string entrySummary
                            required property string entryBody
                            required property int index
                            visible: index === 0
                            width: ListView.view.width
                            height: ListView.view.height
                            spacing: 12
                            Item {
                                Layout.alignment: Qt.AlignTop
                                Layout.preferredWidth: 36
                                Layout.preferredHeight: 36
                                Image {
                                    id: icon
                                    anchors.fill: parent
                                    source: ShellTheme.notificationIcon(notice.entryAppName)
                                    sourceSize: Qt.size(72, 72)
                                    mipmap: true
                                }
                                ShellGlyph { visible: !icon.source.toString(); anchors.centerIn: parent; name: "bell"; size: 21 }
                            }
                            ColumnLayout {
                                Layout.fillWidth: true
                                Layout.minimumWidth: 0
                                Layout.alignment: Qt.AlignTop
                                spacing: 3
                                RowLayout {
                                    Layout.fillWidth: true
                                    Caption {
                                        Layout.fillWidth: true
                                        Layout.minimumWidth: 0
                                        text: notice.entrySummary || notice.entryAppName
                                        font.weight: Font.DemiBold
                                        font.pixelSize: 15
                                    }
                                    Caption {
                                        visible: root.activeAlerts > 1
                                        text: qsTr("+%1").arg(root.activeAlerts - 1)
                                        color: ShellTheme.onSurfaceMuted
                                        font.pixelSize: 12
                                    }
                                }
                                Caption {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    maximumLineCount: 3
                                    wrapMode: Text.Wrap
                                    text: notice.entryBody
                                    color: ShellTheme.onSurfaceMuted
                                }
                                Item { Layout.fillHeight: true }
                            }
                        }
                    }
                }
            }
        }
    }
}
