pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "BarPanelStyles"
    when: windowShown
    visible: true
    width: 560
    height: 480

    QtObject {
        id: preferences
        property bool available: false
        property string controlStyle: "simple"
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
        property bool contrast: false
    }
    Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding { target: ControlMetrics; property: "contrastPreference"; value: preferences.contrast ? Qt.HighContrast : 0 }

    Component {
        id: audioPanel
        AudioPanel {
            audio: ({
                available: true, volume: 75, muted: false, deviceError: "", devicePending: false,
                selectedDevice: "headset", devices: [{token: "desk", label: "Desk speakers"},
                    {token: "headset", label: "Headset"}]
            })
        }
    }
    Component {
        id: calendarPanel
        BarCalendarMonth {
            active: true
            currentTime: new Date(2026, 11, 16, 12)
            occupiedDays: ["2026-12-16"]
        }
    }
    Component {
        id: networkPanel
        NetworkPanel {
            width: 348
            height: 424
            network: ({kind: "wifi", strength: 73, interfaceName: "wlan0", connectionName: "<b>Guest</b>"})
        }
    }

    function init() {
        preferences.contrast = false;
        preferences.appearanceMode = "dark";
        preferences.controlStyle = "simple";
    }

    function test_panelIdentity_data() {
        return [
            {tag: "Simple", style: "simple", heading: 17, radius: 12},
            {tag: "Fluid", style: "fluid", heading: 19, radius: 18},
            {tag: "Structured", style: "structured", heading: 18, radius: 8},
            {tag: "Precise", style: "precise", heading: 16, radius: 5}
        ];
    }

    function test_panelIdentity(data) {
        preferences.controlStyle = data.style;
        const panel = createTemporaryObject(networkPanel, testCase);
        const title = findChild(panel, "barPanelHeading");
        const card = findChild(panel, "networkSummaryCard");
        const label = findChild(panel, "networkConnectionName");
        tryVerify(() => title.visible && !title.truncated && card.height >= label.height && label.height > 0);
        compare(title.font.pixelSize, data.heading);
        compare(title.font.family, ShellTheme.fontFamily);
        compare(title.Accessible.role, Accessible.Heading);
        compare(title.horizontalAlignment, data.style === "fluid" ? Text.AlignHCenter : Text.AlignLeft);
        compare(title.leftPadding > 0, data.style === "structured");
        compare(label.textFormat, Text.PlainText);
        compare(label.text, "<b>Guest</b>");
        compare(card.radius, data.radius);
        compare(!!card.gradient, data.style === "fluid");
        preferences.appearanceMode = "light";
        compare(title.color, ShellTheme.onSurface);
        preferences.contrast = true;
        verify(!card.gradient);
        compare(card.border.width, 1);
        compare(card.border.color, ShellTheme.onSurface);
        panel.settingsPage = true;
        verify(!title.visible && !card.visible);
        verify(label.visible);
    }

    function test_audioCompactAndLiveChanges() {
        const panel = createTemporaryObject(audioPanel, testCase);
        const title = findChild(panel, "barPanelHeading");
        const value = findChild(panel, "audioPercentage");
        const outputs = findChild(panel, "audioOutputs");
        tryCompare(outputs, "currentIndex", 1);
        outputs.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Up);
        tryCompare(outputs, "currentIndex", 0);
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            preferences.controlStyle = style;
            verify(title.visible && !title.truncated && title.x + title.width <= value.x);
            verify(outputs.activeFocus && outputs.currentIndex === 0);
            compare(outputs.currentItem.background.border.width, 2);
            compare(outputs.currentItem.background.border.color, ShellTheme.accentText);
            preferences.contrast = true;
            compare(outputs.currentItem.background.border.width, 3);
            compare(outputs.currentItem.background.border.color, ShellTheme.onSurface);
            preferences.contrast = false;
        }
        panel.height = 140;
        verify(!title.visible && !value.visible);
        verify(outputs.height >= FrameGeometry.audioOutputRowHeight);
        verify(outputs.activeFocus);
    }

    function test_networkTitleStaysVisibleWhenSummaryGrows() {
        preferences.controlStyle = "precise";
        const panel = createTemporaryObject(networkPanel, testCase, {
            height: 210, enabled: false, wifi: {
                active: false, busy: false, adapters: [{ id: "wlan0", connected: true }],
                networks: [{ id: "guest", name: "Guest", adapter: "wlan0", connected: true }]
            }
        });
        const title = findChild(panel, "barPanelHeading");
        const card = findChild(panel, "networkSummaryCard");
        const list = findChild(panel, "wifiNetworkList");
        tryVerify(() => card.height > 0 && title.mapToItem(panel, 0, 0).y >= 0);
        tryVerify(() => list.ScrollBar.vertical.visible && list.rowWidth <= list.ScrollBar.vertical.x);
        const initialHeight = card.height;
        preferences.controlStyle = "fluid";
        tryVerify(() => card.height > initialHeight);
        tryVerify(() => title.mapToItem(panel, 0, 0).y >= 0);
        list.positionViewAtEnd();
        const offset = list.contentY;
        const fullHeight = list.headerItem.height;
        panel.network = { kind: "wifi", connectionName: "Guest", interfaceName: "wlan0", strength: -1 };
        tryVerify(() => list.headerItem.height < fullHeight);
        panel.network = { kind: "wifi", connectionName: "Guest", interfaceName: "wlan0", strength: 100 };
        tryCompare(list.headerItem, "height", fullHeight);
        wait(0);
        compare(list.contentY, offset);
    }

    function test_calendarFocusAndPaging() {
        const panel = createTemporaryObject(calendarPanel, testCase);
        const title = findChild(panel, "calendarMonthTitle");
        const day = findChild(panel, "miniDay-2026-12-16");
        tryVerify(() => day.activeFocus && !title.truncated);
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            preferences.controlStyle = style;
            verify(day.activeFocus && day.Accessible.selected);
            compare(day.background.color, style === "fluid" ? ShellTheme.primary : ShellTheme.primaryContainer);
            compare(day.background.border.width, 2);
            compare(panel.height, FrameGeometry.calendarPanelHeight);
            compare(title.horizontalAlignment, Text.AlignHCenter);
            verify(!title.truncated);
        }
        preferences.controlStyle = "fluid";
        preferences.contrast = true;
        compare(day.background.color, ShellTheme.primaryContainer);
        compare(day.background.border.width, 3);
        compare(day.background.border.color, ShellTheme.onSurface);
        keyClick(Qt.Key_PageDown);
        tryCompare(panel, "selectedDate", "2027-01-16");
    }

    function test_compactCalendarScrollBar() {
        const panel = createTemporaryObject(calendarPanel, testCase, {width: 260, height: 216});
        const scroll = findChild(panel, "calendarMonthScroll");
        const bar = scroll.ScrollBar.vertical;
        tryVerify(() => bar.visible && bar.height === scroll.availableHeight);
        compare(bar.x + bar.width, scroll.width);
        verify(bar.x >= scroll.leftPadding + scroll.availableWidth);
        const gridWidth = scroll.availableWidth;
        panel.height = FrameGeometry.calendarPanelHeight;
        tryVerify(() => !bar.visible);
        compare(scroll.availableWidth, gridWidth);
    }
}
