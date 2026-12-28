pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Effects
import QtQuick.Window
import HyprShelld.UI

Item {
    id: root
    required property var settings
    property string mode: "lock"
    property string selectedElement: "clock"
    property bool editable: false
    property real borderWidth: 1
    property real cornerRadius: 15
    property real displayWidth: 960
    property real displayHeight: 540
    property size wallpaperSize: Qt.size(0, 0)
    property url wallpaperSource: ""
    property string wallpaperFit: "cover"
    property var publishedAppearance: null
    property var desktop: null
    readonly property bool publicPreview: publishedAppearance !== null
    readonly property var previewPalette: publishedAppearance ? publishedAppearance.palette
        : ({canvas: personalColor("canvas"), card: personalColor("card"), onSurface: personalColor("onSurface"),
            primary: personalColor("primary"), outline: personalColor("outline")})
    readonly property string previewFont: publishedAppearance ? publishedAppearance.fontFamily || "Sans"
        : desktop?.fontFamily ?? ShellTheme.fontFamily
    readonly property color previewPrimary: previewPalette.primary
    readonly property color previewOutline: previewPalette.outline
    property bool clockRunning: true
    readonly property bool blurPreviewSupported: GraphicsInfo.api !== GraphicsInfo.Software
    readonly property real previewScale: Math.min(width / displayWidth, height / displayHeight)
    readonly property var geometry: LockLayout.geometry(settings, displayWidth, displayHeight, borderWidth)
    readonly property var nativeColors: LockLayout.colors(previewPalette.canvas, previewPalette.card, previewPalette.onSurface)
    signal elementSelected(string element)
    signal elementMoved(string element, int offsetX, int offsetY)
    objectName: "lockLoginPreview"
    implicitWidth: 480
    implicitHeight: 270

    function personalColor(role: string): color {
        return desktop?.colorFor(ShellTheme.effectiveMode, role) ?? ShellTheme.colorFor(ShellTheme.effectiveMode, role);
    }

    function formatClock(now, seconds) {
        if (!publicPreview) return ShellTime.formatTime(now);
        if (publicTime.revision < 0) return "";
        return publicTime.formatTime(now, seconds);
    }

    TimeFormatter {
        id: publicTime
        hourCycle: root.publishedAppearance ? root.publishedAppearance.time.hourCycle : "24h"
        localeName: root.publishedAppearance ? root.publishedAppearance.time.locale : ""
        leadingZero: root.publishedAppearance ? root.publishedAppearance.time.leadingZero : false
        showPeriod: root.publishedAppearance ? root.publishedAppearance.time.showPeriod : true
    }

    Item {
        id: stage
        width: root.displayWidth
        height: root.displayHeight
        x: (root.width - width * root.previewScale) / 2
        y: (root.height - height * root.previewScale) / 2
        scale: root.previewScale
        transformOrigin: Item.TopLeft
        clip: true
        LayoutMirroring.enabled: false // A physical screen's positions are not language-dependent.
        LayoutMirroring.childrenInherit: true

        DesktopBackdrop {
            id: wallpaper
            objectName: "lockPreviewWallpaper"
            anchors.fill: parent
            source: root.wallpaperSource
            imageSize: root.wallpaperSize
            fit: root.wallpaperFit
            fallback: root.nativeColors.canvas
            visible: !root.blurPreviewSupported
        }
        MultiEffect {
            visible: root.blurPreviewSupported
            anchors.fill: wallpaper
            source: wallpaper
            blurEnabled: root.settings.backgroundBlur > 0
            blur: root.settings.backgroundBlur / 8
            blurMax: 48
        }
        Rectangle {
            anchors.fill: parent
            color: "black"
            opacity: root.settings.backgroundDim
        }
        TimeClock {
            id: clock
            seconds: root.publishedAppearance ? root.publishedAppearance.time.showSeconds : ShellTime.showSeconds
            running: root.visible && root.clockRunning && root.Window.window !== null
                && root.Window.window.visible && root.Window.window.visibility !== Window.Minimized
        }
        Repeater {
            model: ["clock", "avatar", "authentication", "controls"]
            delegate: Item {
                id: element
                required property string modelData
                readonly property var bounds: root.geometry[modelData] || {x: 0, y: 0, width: 0, height: 0}
                x: bounds.x
                y: bounds.y
                width: bounds.width
                height: bounds.height
                objectName: "lockPreviewElement-" + modelData

                Rectangle {
                    anchors.fill: parent
                    visible: element.modelData !== "controls"
                    color: element.modelData === "authentication" ? root.previewOutline : root.nativeColors.card
                    radius: element.modelData === "avatar" ? width / 2
                        : root.cornerRadius + (element.modelData === "authentication" ? root.borderWidth : 0)
                }
                Rectangle {
                    visible: element.modelData === "authentication"
                    anchors.fill: parent
                    anchors.margins: root.borderWidth
                    radius: root.cornerRadius
                    color: root.nativeColors.card
                }
                Label {
                    anchors.fill: parent
                    anchors.margins: element.modelData === "authentication" ? root.borderWidth : 0
                    visible: element.modelData === "clock" || element.modelData === "authentication"
                    text: element.modelData === "clock" ? root.formatClock(clock.now, clock.seconds)
                        : root.mode === "login" ? qsTr("Username") : qsTr("Password")
                    font.family: root.previewFont
                    // The native renderer's font_size is in Pango points.
                    // Match its 96-dpi reference instead of treating points as pixels.
                    font.pixelSize: element.modelData === "clock" ? 40 * 96 / 72 : 16 * 96 / 72
                    color: root.nativeColors.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    leftPadding: 16
                    rightPadding: 16
                    topPadding: 0
                    bottomPadding: 0
                }
                Image {
                    anchors.centerIn: parent
                    width: parent.width
                    height: parent.height
                    visible: element.modelData === "avatar"
                    source: {
                        if (element.modelData !== "avatar") return "";
                        if (root.publicPreview) {
                            // QIcon theme selection is process-global. This read-only
                            // preview must never replace the desktop's current theme.
                            return ShellTheme.identity.neutralAvatarSource(root.previewPrimary, root.nativeColors.canvas);
                        }
                        const theme = ShellTheme.iconTheme;
                        if (root.desktop && root.desktop.iconTheme !== theme)
                            return root.desktop.themedIcon("avatar-default-symbolic",
                                ShellTheme.identity.neutralAvatarSource(root.previewPrimary, root.nativeColors.canvas).toString());
                        return ShellTheme.identity.avatarSource(root.previewPrimary, root.nativeColors.canvas);
                    }
                    Accessible.ignored: true
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.bottom: parent.bottom
                    anchors.bottomMargin: 4
                    spacing: 8
                    visible: element.modelData === "controls"
                    Repeater {
                        model: [qsTr("Sleep"), qsTr("Restart"), qsTr("Off"), qsTr("Mute"), "−", "+"]
                        delegate: Rectangle {
                            required property string modelData
                            required property int index
                            width: 56
                            height: 44
                            color: root.nativeColors.card
                            radius: 8
                            opacity: root.mode === "login" && index >= 3 ? 0.45 : 1
                            Label {
                                anchors.fill: parent
                                text: parent.modelData
                                font.family: root.previewFont
                                font.pixelSize: 11 * 96 / 72
                                color: root.nativeColors.foreground
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                            }
                        }
                    }
                }
                Label {
                    width: parent.width
                    height: 32
                    visible: element.modelData === "controls"
                    background: Rectangle { color: root.nativeColors.card; radius: 8 }
                    text: root.mode === "login"
                        ? qsTr("Keyboard layout · Caps Lock status\nAudio unavailable before sign-in")
                        : qsTr("Keyboard layout · Caps Lock status\nVolume status")
                    font.family: root.previewFont
                    font.pixelSize: 8 * 96 / 72
                    color: root.nativeColors.foreground
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                }
                Item {
                    x: 0
                    y: element.height + 8
                    width: element.width
                    height: 54
                    visible: element.modelData === "authentication" && root.mode === "login"
                    Rectangle {
                        anchors.fill: parent
                        z: -1
                        color: root.nativeColors.card
                        radius: root.cornerRadius
                    }
                    Column {
                        anchors.fill: parent
                        spacing: 6
                    Label {
                        width: parent.width
                        height: 24
                        text: qsTr("HyprShelld ▾")
                        font.family: root.previewFont
                        font.pixelSize: 16
                        color: root.nativeColors.foreground
                        horizontalAlignment: Text.AlignHCenter
                    }
                    Label {
                        width: parent.width
                        height: 24
                        text: qsTr("Login messages appear here")
                        font.family: root.previewFont
                        font.pixelSize: 16
                        color: root.nativeColors.foreground
                        horizontalAlignment: Text.AlignHCenter
                    }
                    }
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -6
                    color: "transparent"
                    border.width: 2
                    border.color: ShellTheme.primary
                    radius: element.modelData === "avatar" ? width / 2 : root.cornerRadius + 6
                    visible: root.editable && root.selectedElement === element.modelData
                }
                MouseArea {
                    anchors.fill: parent
                    enabled: root.editable
                    cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
                    property point startPoint
                    property int startX
                    property int startY
                    onPressed: mouse => {
                        root.elementSelected(element.modelData);
                        startPoint = mapToItem(stage, mouse.x, mouse.y);
                        startX = root.settings[element.modelData].offsetX;
                        startY = root.settings[element.modelData].offsetY;
                    }
                    onPositionChanged: mouse => {
                        if (!pressed) return;
                        const point = mapToItem(stage, mouse.x, mouse.y);
                        root.elementMoved(element.modelData,
                            Math.max(-400, Math.min(400, Math.round(startX + point.x - startPoint.x))),
                            Math.max(-400, Math.min(400, Math.round(startY + point.y - startPoint.y))));
                    }
                }
            }
        }
    }
}
