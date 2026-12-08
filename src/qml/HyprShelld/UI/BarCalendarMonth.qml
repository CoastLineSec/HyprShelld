pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property bool active
    property string weekStart: "follow-region"
    property date currentTime: clock.now
    property date selection: currentTime
    readonly property string selectedDate: grid.dateKey(selection)
    readonly property string today: grid.dateKey(currentTime)
    readonly property var regionalLocale: Qt.locale(ShellTime.localeName)
    readonly property bool canGoBack: selection.getFullYear() > 1900 || selection.getMonth() > 0
    readonly property bool canGoForward: selection.getFullYear() < 9999 || selection.getMonth() < 11
    signal timeSettingsRequested()

    objectName: "barCalendarMonth"
    implicitWidth: FrameGeometry.calendarPanelWidth
    implicitHeight: FrameGeometry.calendarPanelHeight
    clip: true
    focus: true
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    function focusSelectedDay() {
        if (active && enabled && visible)
            grid.focusSelectedDay();
    }
    function resetToToday() {
        selection = currentTime;
        Qt.callLater(focusSelectedDay);
    }
    function shiftMonth(offset) {
        if ((offset < 0 && !canGoBack) || (offset > 0 && !canGoForward))
            return;
        const target = new Date(selection.getFullYear(), selection.getMonth() + offset + 1, 0, 12);
        target.setDate(Math.min(selection.getDate(), target.getDate()));
        selection = target;
        Qt.callLater(focusSelectedDay);
    }
    onActiveChanged: { if (active) resetToToday(); }
    // The host enables the controls when its opening animation finishes.
    onEnabledChanged: { if (active && enabled) Qt.callLater(focusSelectedDay); }
    Component.onCompleted: { if (active) resetToToday(); }

    TimeClock {
        id: clock
        running: root.active && root.visible
    }

    Keys.onPressed: event => {
        if (!root.active || event.modifiers !== Qt.NoModifier)
            return;
        switch (event.key) {
        case Qt.Key_PageUp: root.shiftMonth(-1); break;
        case Qt.Key_PageDown: root.shiftMonth(1); break;
        case Qt.Key_T: root.resetToToday(); break;
        default: return;
        }
        event.accepted = true;
    }

    component CalendarAction: AbstractButton {
        id: action
        property string actionName: text
        property bool arrow: false
        implicitWidth: Math.max(34, actionLabel.implicitWidth + 16)
        implicitHeight: 34
        hoverEnabled: true
        Accessible.name: actionName
        Keys.onReturnPressed: click()
        Keys.onEnterPressed: click()
        contentItem: Text {
            id: actionLabel
            text: action.text
            textFormat: Text.PlainText
            elide: Text.ElideRight
            font.family: ShellTheme.fontFamily
            font.pixelSize: action.arrow ? 22 : 13
            color: !action.enabled ? ShellTheme.onSurfaceDisabled : ShellTheme.primary
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
        }
        background: Rectangle {
            radius: 8
            color: action.down ? ShellTheme.surfacePressed : action.hovered ? ShellTheme.surfaceHover : "transparent"
            border.width: action.visualFocus ? 1 : 0
            border.color: ShellTheme.primary
        }
    }

    ScrollView {
        id: viewport
        anchors.fill: parent
        padding: 10
        clip: true
        contentWidth: availableWidth
        contentHeight: body.height
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: body
            width: viewport.availableWidth
            height: Math.max(header.implicitHeight + grid.implicitHeight + footer.implicitHeight + 2 * spacing,
                root.height - viewport.topPadding - viewport.bottomPadding)
            spacing: 4

            RowLayout {
                id: header
                Layout.fillWidth: true
                spacing: 4
                CalendarAction {
                    objectName: "calendarPreviousMonth"
                    text: root.LayoutMirroring.enabled ? "›" : "‹"
                    arrow: true
                    actionName: qsTr("Previous month")
                    enabled: root.canGoBack
                    onClicked: root.shiftMonth(-1)
                }
                Label {
                    objectName: "calendarMonthTitle"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: root.selection.toLocaleDateString(root.regionalLocale, "MMMM yyyy")
                    textFormat: Text.PlainText
                    font.family: ShellTheme.fontFamily
                    font.pixelSize: 17
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    horizontalAlignment: Text.AlignHCenter
                    elide: Text.ElideRight
                    Accessible.role: Accessible.Heading
                }
                CalendarAction {
                    objectName: "calendarNextMonth"
                    text: root.LayoutMirroring.enabled ? "‹" : "›"
                    arrow: true
                    actionName: qsTr("Next month")
                    enabled: root.canGoForward
                    onClicked: root.shiftMonth(1)
                }
            }

            CalendarMonth {
                id: grid
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: implicitHeight
                month: root.selection
                selectedDate: root.selectedDate
                today: root.today
                firstDayOfWeek: root.weekStart === "monday" ? Locale.Monday
                    : root.weekStart === "sunday" ? Locale.Sunday : root.regionalLocale.firstDayOfWeek
                miniature: true
                singleTabStop: true
                weekdayFontSize: 12
                dayFontSize: 14
                onDaySelected: key => {
                    // Parse as a civil date. A date-only ISO string parsed as UTC can cross a local day boundary.
                    const parts = key.split("-").map(Number);
                    root.selection = new Date(parts[0], parts[1] - 1, parts[2], 12);
                    Qt.callLater(root.focusSelectedDay);
                }
            }
            RowLayout {
                id: footer
                Layout.fillWidth: true
                CalendarAction {
                    objectName: "calendarToday"
                    text: qsTr("Today")
                    enabled: root.selectedDate !== root.today
                    onClicked: root.resetToToday()
                }
                Item { Layout.fillWidth: true }
                CalendarAction {
                    objectName: "calendarTimeSettings"
                    text: qsTr("Time settings")
                    onClicked: root.timeSettingsRequested()
                }
            }
        }
    }
}
