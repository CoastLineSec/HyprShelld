pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window

Item {
    id: root

    property bool showSeconds: ShellTime.showSeconds
    property bool vertical: false
    property bool interactive: true
    property bool keyboardNavigationEnabled: true
    property bool animationsEnabled: true
    property bool clockRunning: true
    property date currentTime: clock.now
    readonly property string displayText: ShellTime.formatTime(
        root.currentTime, root.showSeconds
    )

    readonly property string stackedText: {
        if (!vertical || !displayText)
            return "";
        const formatter = ShellTime.formatter;
        const hour = currentTime.getHours();
        const twelveHour = formatter.hourCycle === "12h";
        const hourDigits = twelveHour && !formatter.leadingZero ? 1 : 2;
        const lines = [
            formatter.localizedNumber(twelveHour ? (hour + 11) % 12 + 1 : hour, hourDigits),
            formatter.localizedNumber(currentTime.getMinutes(), 2)
        ];
        if (showSeconds)
            lines.push(formatter.localizedNumber(currentTime.getSeconds(), 2));
        if (twelveHour && formatter.showPeriod)
            lines.push(formatter.dayPeriods[hour < 12 ? 0 : 1]);
        return lines.join("\n");
    }

    signal requested()

    objectName: "timeWidget"
    implicitWidth: vertical ? 40 : Math.max(44, timeLabel.implicitWidth + 20)
    implicitHeight: vertical ? Math.max(44, timeLabel.implicitHeight + 8) : 40

    TimeClock {
        id: clock
        objectName: "timeWidgetClock"
        running: root.visible && root.clockRunning && root.width > 0
            && root.height > 0
            && root.Window.window !== null
            && root.Window.window.visibility !== Window.Hidden
            && root.Window.window.visibility !== Window.Minimized
        seconds: root.showSeconds
    }

    AbstractButton {
        font.family: ShellTheme.fontFamily
        id: button
        objectName: "timeWidgetControl"
        anchors.fill: parent
        enabled: root.interactive
        hoverEnabled: enabled
        focusPolicy: root.keyboardNavigationEnabled && enabled
            ? Qt.StrongFocus : Qt.NoFocus
        padding: 0
        Accessible.role: Accessible.Button
        Accessible.name: ShellTime.formatAccessibleTime(
            root.currentTime, root.showSeconds
        ) || qsTr("Time settings")
        Accessible.description: qsTr("Open Time settings")
        onClicked: root.requested()

        background: Rectangle {
            radius: Math.min(12, height / 2)
            color: button.down ? ShellTheme.surfacePressed
                : button.hovered || button.visualFocus
                    ? ShellTheme.surfaceHover : "transparent"
            border.width: button.visualFocus ? 1 : 0
            border.color: ShellTheme.primary
            Behavior on color {
                enabled: root.animationsEnabled
                ColorAnimation { duration: ShellTheme.transitionDuration }
            }
        }
        contentItem: Text {
            font.family: ShellTheme.fontFamily
            id: timeLabel
            objectName: "timeWidgetLabel"
            text: root.vertical ? root.stackedText : root.displayText
            textFormat: Text.PlainText
            wrapMode: root.vertical ? Text.Wrap : Text.NoWrap
            color: ShellTheme.onSurface
            font.pixelSize: 14
            font.weight: Font.Medium
            font.features: { "tnum": 1 }
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            Accessible.ignored: true
        }
        ToolTip.visible: hovered && enabled
        ToolTip.text: qsTr("Time settings")
        ToolTip.delay: 500
    }
}
