pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window

Item {
    id: root

    property string labelFamily: ShellTheme.fontFamily
    property color labelInk: ShellTheme.onSurface
    property color mutedInk: ShellTheme.onSurfaceMuted
    property color dateInk: ShellTheme.primary
    property color separatorInk: ShellTheme.outline
    property bool showSeconds: ShellTime.showSeconds
    property bool vertical: false
    property bool interactive: true
    property bool selected: false
    property bool keyboardNavigationEnabled: true
    property bool animationsEnabled: true
    property bool clockRunning: true
    property date currentTime: clock.now
    property var clockService: null
    property bool quickClock: false
    // The timer changes the face size, so its subscription cannot depend on
    // the measured width or height.
    readonly property bool onScreen: visible && clockRunning && Window.window !== null
        && Window.window.visibility !== Window.Hidden && Window.window.visibility !== Window.Minimized
    readonly property BarClockSummary clockSummary: BarClockSummary {
        service: root.onScreen ? root.clockService : null
        now: root.currentTime
    }
    property var widgetSettings: TimeWidgetSettings.legacyDefaults
    readonly property var faceSettings: root.widgetSettings?.displayMode
        ? root.widgetSettings : TimeWidgetSettings.legacyDefaults
    readonly property bool opensCalendar: faceSettings.clickAction === "calendar"
    readonly property string actionText: opensCalendar
        ? (selected ? qsTr("Close calendar") : qsTr("Open calendar")) : qsTr("Open Time settings")
    readonly property string description: !clockSummary.service ? actionText
        : [clockSummary.description, actionText, qsTr("Right-click or press Shift+F10 for Clock")]
            .filter(line => line.length).join("\n")
    readonly property bool showsTime: faceSettings.displayMode !== "date"
    readonly property bool showsDate: faceSettings.displayMode !== "time"
    readonly property bool combined: showsTime && showsDate
    readonly property bool dateFirst: combined && faceSettings.order === "date-first"
    readonly property bool stackedFace: combined && faceSettings.layout === "stacked"
    readonly property string timeText: showsTime ? ShellTime.formatTime(currentTime, showSeconds) : ""
    readonly property string dateText: showsDate ? ShellTime.formatDate(
        currentTime, faceSettings.dateStyle, faceSettings.customDateFormat) : ""
    readonly property string displayText: (dateFirst ? [dateText, timeText] : [timeText, dateText])
        .filter(text => text.length).join(stackedFace ? "\n" : " • ")
    readonly property string fullDateTime: {
        const date = ShellTime.formatDate(currentTime, "long");
        const time = ShellTime.formatAccessibleTime(currentTime, showSeconds);
        return date && time ? qsTr("%1, %2").arg(date).arg(time) : "";
    }

    readonly property string stackedTime: {
        if (!vertical || !timeText)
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
    signal clockRequested()

    function openClock() {
        if (!interactive || !clockSummary.service)
            return;
        quickClock = true;
        clockRequested();
    }

    objectName: "timeWidget"
    implicitWidth: vertical ? 40 : timerWidth + Math.max(44, 20 + (stackedFace
        ? Math.max(timeLabel.implicitWidth, dateLabel.implicitWidth)
        : timeLabel.implicitWidth + dateLabel.implicitWidth + (combined ? face.inlineGap : 0)))
    implicitHeight: vertical ? Math.max(44, 8 + face.height) + timerHeight : 40
    readonly property real timerWidth: !vertical && countdown.text ? countdown.implicitWidth + 14 : 0
    readonly property real timerHeight: vertical && countdown.text ? countdown.implicitHeight + 10 : 0
    readonly property real horizontalSpace: Math.max(0, width - 20 - button.rightPadding)

    TimeClock {
        id: clock
        objectName: "timeWidgetClock"
        running: root.onScreen && root.width > 0 && root.height > 0
        seconds: root.showSeconds || !!root.clockSummary.nearest
    }

    AbstractButton {
        font.family: root.labelFamily
        id: button
        objectName: "timeWidgetControl"
        anchors.fill: parent
        enabled: root.interactive
        hoverEnabled: enabled
        focusPolicy: root.keyboardNavigationEnabled && enabled
            ? Qt.StrongFocus : Qt.NoFocus
        padding: 0
        rightPadding: countdown.visible ? root.timerWidth : 0
        bottomPadding: countdown.visible ? root.timerHeight : 0
        Accessible.role: Accessible.Button
        Accessible.name: root.fullDateTime || (root.opensCalendar ? qsTr("Calendar") : qsTr("Time settings"))
        Accessible.description: root.description
        Accessible.checkable: root.opensCalendar
        Accessible.checked: root.opensCalendar && root.selected
        onClicked: {
            root.quickClock = false;
            root.requested();
        }
        Keys.onPressed: event => {
            if (root.clockSummary.service && (event.key === Qt.Key_Menu
                    || (event.key === Qt.Key_F10 && event.modifiers === Qt.ShiftModifier))) {
                root.openClock();
                event.accepted = true;
            }
        }
        TapHandler {
            enabled: !!root.clockSummary.service
            acceptedButtons: Qt.RightButton
            onTapped: root.openClock()
        }

        Text {
            id: countdown
            objectName: "timeWidgetCountdown"
            text: !root.showsTime ? "" : root.vertical
                ? root.clockSummary.countdown.split(":").join("\n") : root.clockSummary.countdown
            visible: text.length > 0 && (root.vertical
                ? root.width >= implicitWidth + 6 && root.height >= root.timerHeight + face.height + 8
                : root.width >= root.timerWidth + timeLabel.implicitWidth + 20)
            x: root.vertical ? (root.width - width) / 2 : root.width - width - 10
            y: root.vertical ? root.height - height - 6 : (root.height - height) / 2
            color: ShellTheme.accentText
            font.family: root.labelFamily
            font.weight: Font.DemiBold
            font.pixelSize: 12
            font.features: { "tnum": 1 }
            textFormat: Text.PlainText
            horizontalAlignment: Text.AlignHCenter
            Accessible.ignored: true
            Rectangle {
                z: -1
                anchors.centerIn: parent
                width: parent.width + (root.vertical ? 6 : 10)
                height: parent.height + 4
                radius: Math.min(ControlMetrics.menuRadius, 6)
                color: Qt.alpha(ShellTheme.primary, 0.13)
                border.width: ControlMetrics.highContrast ? 1 : 0
                border.color: countdown.color
            }
        }

        background: BarWidgetBackground {
            control: button
            selected: root.selected
            height: parent.height
            animationsEnabled: root.animationsEnabled
        }
        contentItem: Item {
            clip: true
            BarWidgetFace {
                id: face
                readonly property bool column: root.vertical || root.stackedFace
                readonly property int inlineGap: 13
                readonly property real gap: !root.timeText || !root.dateText ? 0
                    : root.vertical ? 7 : root.stackedFace || dateLabel.width === 0 ? 0 : inlineGap
                readonly property Item first: root.dateFirst ? dateLabel : timeLabel
                stackAlignment: column && root.combined ? (root.faceSettings.stackAlignment ?? "center") : "center"
                horizontalInset: root.vertical ? Math.min(4, Math.max(0, (root.width - 24) / 2)) : 10
                width: column ? Math.max(timeLabel.width, dateLabel.width)
                    : timeLabel.width + gap + dateLabel.width
                height: column ? timeLabel.rowHeight + gap + dateLabel.rowHeight
                    : Math.max(timeLabel.rowHeight, dateLabel.rowHeight)
                // Both rows remain visible even at the minimum horizontal bar height.
                scale: root.stackedFace && !root.vertical && height > 0
                    ? Math.min(1, root.height / height) : 1

                FaceLabel {
                    id: timeLabel
                    objectName: "timeWidgetLabel"
                    visible: root.showsTime
                    trailing: root.dateFirst
                    part: "time"
                    width: !root.showsTime ? 0 : root.vertical ? root.width - 2 * face.horizontalInset
                        : Math.min(implicitWidth, root.horizontalSpace)
                    text: root.vertical ? root.stackedTime : root.timeText
                }
                Rectangle {
                    visible: face.gap > 0
                    width: root.vertical ? Math.min(20, root.width * 0.6) : 3
                    height: root.vertical ? 1 : 3
                    x: root.vertical ? face.rowX(width) : face.first.width + (face.gap - width) / 2
                    y: root.vertical ? face.first.height + (face.gap - height) / 2 : (face.height - height) / 2
                    radius: height / 2
                    color: root.separatorInk
                }
                FaceLabel {
                    id: dateLabel
                    objectName: "timeWidgetDateLabel"
                    visible: root.showsDate
                    trailing: !root.dateFirst
                    part: "date"
                    readonly property real availableWidth: root.combined && !root.stackedFace
                        ? Math.max(0, root.horizontalSpace - timeLabel.width - face.inlineGap) : root.horizontalSpace
                    width: !root.showsDate ? 0 : root.vertical ? root.width - 2 * face.horizontalInset
                        : Math.min(implicitWidth, availableWidth)
                    text: root.showsDate && root.vertical ? ShellTime.stackedDate(root.currentTime) : root.dateText
                }
            }
        }
        ToolTip.visible: hovered && enabled && !root.selected
        ToolTip.text: root.fullDateTime.length
            ? qsTr("%1\n%2").arg(root.fullDateTime).arg(root.description) : root.description
        ToolTip.delay: 500
    }

    component FaceLabel: Text {
        required property bool trailing
        required property string part
        readonly property bool emphasized: root.stackedFace && root.faceSettings.emphasis === part
        readonly property bool subdued: root.stackedFace && !emphasized
            && (root.faceSettings.emphasis === "time" || root.faceSettings.emphasis === "date")
        x: face.column ? face.rowX(width) : trailing ? face.width - width : 0
        y: face.column ? (trailing ? face.height - height : 0) : (face.height - height) / 2
        readonly property real rowHeight: text.length > 0 ? implicitHeight : 0
        elide: root.vertical ? Text.ElideNone : Text.ElideRight
        textFormat: Text.PlainText
        wrapMode: root.vertical ? Text.Wrap : Text.NoWrap
        color: subdued ? root.mutedInk
            : root.vertical && part === "date" && !emphasized ? root.dateInk : root.labelInk
        font.family: root.labelFamily
        font.pixelSize: emphasized ? 16 : subdued ? 12 : 14
        font.weight: emphasized || (!subdued && !root.vertical) ? Font.DemiBold : subdued ? Font.Normal : Font.Medium
        font.features: { "tnum": 1 }
        horizontalAlignment: face.textAlignment
        verticalAlignment: Text.AlignVCenter
        Accessible.ignored: true
    }
}
