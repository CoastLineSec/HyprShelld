pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "TimeVisualCapture"
    when: windowShown
    QtObject {
        id: preferences
        property string timeHourCycle: "12h"
        property string timeLocale: "en-US"
        property bool timeLeadingZero: true
        property bool timeShowPeriod: true
        property bool timeShowSeconds: true
    }
    Component {
        id: harness
        ApplicationWindow {
            id: window
            width: 720; height: 700; visible: true
            property alias item: page
            color: ShellTheme.canvas
            palette.window: ShellTheme.canvas
            palette.windowText: ShellTheme.onSurface
            palette.base: ShellTheme.card
            palette.text: ShellTheme.onSurface
            palette.button: ShellTheme.floating
            palette.buttonText: ShellTheme.onSurface
            palette.highlight: ShellTheme.primary
            palette.highlightedText: ShellTheme.primaryForeground
            palette.placeholderText: ShellTheme.onSurfaceMuted
            palette.mid: ShellTheme.outline
            palette.dark: ShellTheme.outlineStrong
            palette.light: ShellTheme.floating
            palette.disabled.text: ShellTheme.onSurfaceDisabled
            palette.disabled.buttonText: ShellTheme.onSurfaceDisabled
            Settings.TimePage {
                id: page
                anchors.fill: parent
                serviceAvailable: true
                preferencesSupported: true
                secondsSupported: true
                showSeconds: preferences.timeShowSeconds
                hourCycle: preferences.timeHourCycle
                localeName: preferences.timeLocale
                leadingZero: preferences.timeLeadingZero
                showPeriod: preferences.timeShowPeriod
            }
        }
    }
    function test_capture_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const cycle of ["12h", "24h"])
                for (const size of ["wide", "compact", "compact-scrolled"])
                    rows.push({tag: "unified-" + cycle + "-" + mode + "-" + size, cycle, mode, size});
        return rows;
    }
    function test_capture(data) {
        ShellTheme.previewMode = data.mode;
        ShellTime.preferenceProvider = preferences;
        preferences.timeHourCycle = data.cycle;
        const window = createTemporaryObject(harness, testCase, {
            width: data.size === "wide" ? 720 : 423,
            height: data.size === "wide" ? 1000 : 480
        });
        verify(window !== null);
        tryVerify(() => window.item !== null);
        waitForRendering(window.item);
        wait(200);
        if (data.size === "compact-scrolled") {
            const scroll = findChild(window.item, "timeSettingsScroll");
            scroll.contentItem.contentY = scroll.contentItem.contentHeight - scroll.availableHeight;
            waitForRendering(window.item);
        }
        const path = "/tmp/hyprshelld-time-" + data.tag + ".png";
        let saved = false;
        let completed = false;
        window.item.grabToImage(result => { saved = result.saveToFile(path); completed = true; });
        tryVerify(() => completed, 5000);
        verify(saved, path);
    }
    function cleanupTestCase() {
        ShellTheme.previewMode = "";
        ShellTime.preferenceProvider = null;
    }
}
