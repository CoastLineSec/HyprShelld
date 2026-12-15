pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

AbstractButton {
    id: root

    required property var provider
    property var displaySettings: KeepAwakeWidgetSettings.defaults
    property string edge: "top"
    property bool selected: false
    signal menuRequested()

    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property bool isOn: provider.active
    readonly property bool available: displaySettings.scope === "suspend" || provider.displayAvailable
    readonly property bool canStart: enabled && available && !provider.busy
    readonly property int seconds: provider.remainingSeconds
    readonly property string remaining: {
        if (!isOn) return "";
        if (seconds < 0) return "∞";
        if (seconds < 60) return qsTr("%1s").arg(seconds);
        return qsTr("%1m").arg(Math.ceil(seconds / 60));
    }
    readonly property string statusText: {
        if (provider.busy) return qsTr("Updating…");
        if (!isOn) return available ? qsTr("Off") : qsTr("Display control unavailable");
        if (seconds < 0) return qsTr("Until turned off");
        return qsTr("%1 remaining").arg(remaining);
    }
    readonly property string summary: {
        const lines = [qsTr("Keep Awake · %1").arg(statusText), scopeText(isOn ? provider.scope : displaySettings.scope)];
        if (provider.errorMessage) lines.push(provider.errorMessage);
        else if (isOn) lines.push(qsTr("Click to turn off"));
        else if (available) lines.push(qsTr("Click to start · %1").arg(durationText(displaySettings.duration)));
        lines.push(qsTr("Right-click for controls"));
        return lines.join("\n");
    }

    function durationText(duration: string): string {
        if (duration === "indefinite") return qsTr("Until turned off");
        if (duration === "120") return qsTr("2 hours");
        if (duration === "60") return qsTr("1 hour");
        return qsTr("%1 minutes").arg(duration);
    }

    function scopeText(scope: string): string {
        if (scope === "display") return qsTr("Keep the display on");
        if (scope === "suspend") return qsTr("Prevent automatic suspend");
        return qsTr("Keep the display on and prevent automatic suspend");
    }

    function toggleSession() {
        if (!enabled || provider.busy) return;
        if (isOn) provider.stop();
        else if (available) provider.start(displaySettings.duration, displaySettings.scope);
    }

    objectName: "keepAwakeButton"
    padding: 0
    hoverEnabled: true
    implicitWidth: vertical ? 40 : Math.max(40, face.implicitWidth + 14)
    implicitHeight: vertical ? Math.max(40, face.implicitHeight + 10) : 40
    text: qsTr("Keep Awake")
    Accessible.name: text
    Accessible.description: summary
    Accessible.checkable: true
    Accessible.checked: isOn
    Accessible.ignored: !enabled
    onClicked: {
        if (!enabled) return;
        if (selected || (!isOn && !available)) menuRequested();
        else toggleSession();
    }
    onPressAndHold: menuRequested()
    Keys.onMenuPressed: menuRequested()
    Keys.onDownPressed: menuRequested()
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    TapHandler {
        acceptedButtons: Qt.RightButton
        onTapped: root.menuRequested()
    }

    background: Rectangle {
        anchors.centerIn: parent
        width: parent.width
        height: root.vertical ? parent.height : Math.min(parent.height, 32)
        radius: ControlMetrics.radius(height)
        color: root.down ? ShellTheme.surfacePressed
            : root.selected || root.hovered ? ShellTheme.surfaceHover : "transparent"
        border.width: root.visualFocus || root.selected || (ControlMetrics.precise && root.hovered) ? 1 : 0
        border.color: root.visualFocus ? ShellTheme.primary : ShellTheme.outline
    }
    contentItem: Item {
        Grid {
            id: face
            anchors.centerIn: parent
            columns: root.vertical ? 1 : 2
            horizontalItemAlignment: Grid.AlignHCenter
            verticalItemAlignment: Grid.AlignVCenter
            spacing: root.vertical ? 3 : 6
            scale: Math.min(1, root.width / Math.max(1, width), root.height / Math.max(1, height))

            Shape {
                id: cup
                objectName: "keepAwakeIcon"
                width: 20
                height: 20
                readonly property color ink: root.isOn ? ShellTheme.primary
                    : root.available ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                ShapePath {
                    strokeColor: cup.ink
                    strokeWidth: 1.6
                    joinStyle: ShapePath.RoundJoin
                    fillColor: root.isOn ? cup.ink : "transparent"
                    PathSvg { path: "M2.5,4 H14.5 V10 Q14.5,15 9.5,15 H7.5 Q2.5,15 2.5,10 Z" }
                }
                ShapePath {
                    strokeColor: cup.ink
                    strokeWidth: 1.6
                    capStyle: ShapePath.RoundCap
                    fillColor: "transparent"
                    PathSvg { path: "M14.5,5 H16 A2.5,2.5 0 0 1 16,10 H14.5 M2,18 H15" }
                }
            }
            Text {
                objectName: "keepAwakeRemaining"
                visible: root.isOn && root.displaySettings.display === "icon-remaining"
                text: root.remaining
                textFormat: Text.PlainText
                width: Math.min(implicitWidth, root.vertical ? Math.max(1, root.width - 4) : 100)
                font.family: ShellTheme.fontFamily
                font.pixelSize: 14
                font.weight: Font.DemiBold
                fontSizeMode: Text.HorizontalFit
                minimumPixelSize: 9
                elide: Text.ElideRight
                color: ShellTheme.onSurface
                Accessible.ignored: true
            }
        }
    }
    BarToolTip {
        parent: root
        edge: root.edge
        visible: root.enabled && root.visible && root.hovered && !root.selected && !root.down
        text: root.summary
    }
}
