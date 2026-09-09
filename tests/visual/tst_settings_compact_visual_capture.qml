pragma ComponentBehavior: Bound

import "." as Visual
import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "SettingsCompactVisualCapture"
    when: windowShown

    Component {
        id: harnessComponent

        Visual.HyprlandSettingsVisualHarness {
            autoCapture: false
        }
    }

    function test_capture_data() {
        const rows = [];
        for (const scene of ["appearance-visuals", "windows-layout"]) {
            for (const theme of ["dark", "light"]) {
                for (const rtl of [false, true]) {
                    rows.push({
                        tag: scene + "-" + theme + (rtl ? "-rtl" : "-ltr"),
                        scene: scene,
                        theme: theme,
                        rtl: rtl
                    });
                }
            }
        }
        return rows;
    }

    function test_capture(data) {
        const window = createTemporaryObject(harnessComponent, testCase, {
            sceneName: data.scene,
            themeMode: data.theme,
            width: 423,
            height: 480,
            visible: true
        });
        verify(window !== null);
        tryCompare(window, "fixtureReady", true, 5000);
        const page = window.pageItem;
        page.LayoutMirroring.enabled = data.rtl;
        page.LayoutMirroring.childrenInherit = true;
        waitForRendering(window.renderedItem);
        wait(ShellTheme.transitionDuration + 40);

        const scroll = findChild(page, data.scene === "windows-layout"
            ? "windowsOptionsScrollView" : "appearanceOptionsScrollView");
        verify(scroll !== null);
        verify(scroll.height >= 100, "Options retain a usable compact viewport");
        verify(scroll.contentWidth <= scroll.availableWidth + 0.5);
        const position = scroll.mapToItem(page, 0, 0);
        verify(position.y + scroll.height <= page.height + 0.5);

        const output = "/tmp/hyprshelld-settings-compact-" + data.tag + ".png";
        let saved = false;
        let completed = false;
        window.renderedItem.grabToImage(result => {
            saved = result.saveToFile(output);
            completed = true;
        });
        tryVerify(() => completed, 5000);
        verify(saved, output);
        window.destroy();
    }

    function cleanupTestCase() {
        ShellTheme.previewMode = "";
    }
}
