pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI
import "." as Visual

TestCase {
    id: testCase
    name: "WallpaperSettingsVisualCapture"
    when: windowShown

    Component {
        id: harness
        Visual.WallpaperSettingsVisualHarness {}
    }
    function test_capture_data() {
        const rows = [];
        for (const theme of ["dark", "light"]) {
            for (const direction of [Qt.LeftToRight, Qt.RightToLeft]) {
                for (const compact of [false, true]) {
                    rows.push({
                        tag: theme + "-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                        theme: theme,
                        direction: direction,
                        width: compact ? 423 : 850,
                        height: compact ? 480 : 900,
                        scene: "default"
                    });
                    rows.push({
                        tag: theme + "-pair-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                        theme: theme,
                        direction: direction,
                        width: compact ? 423 : 850,
                        height: compact ? 480 : 900,
                        scene: "pair"
                    });
                }
            }
            rows.push({
                tag: theme + "-portrait",
                theme: theme,
                direction: Qt.LeftToRight,
                width: 850,
                height: 900,
                scene: "portrait"
            });
            rows.push({
                tag: theme + "-pair-portrait",
                theme: theme,
                direction: Qt.LeftToRight,
                width: 850,
                height: 900,
                scene: "pair-portrait"
            });
            rows.push({
                tag: theme + "-pair-appearance-unavailable",
                theme: theme,
                direction: Qt.RightToLeft,
                width: 423,
                height: 480,
                scene: "pair-appearance-unavailable"
            });
            rows.push({
                tag: theme + "-disconnected",
                theme: theme,
                direction: Qt.LeftToRight,
                width: 850,
                height: 900,
                scene: "disconnected"
            });
            rows.push({
                tag: theme + "-conflict",
                theme: theme,
                direction: Qt.LeftToRight,
                width: 850,
                height: 900,
                scene: "conflict"
            });
            rows.push({
                tag: theme + "-external-owner",
                theme: theme,
                direction: Qt.LeftToRight,
                width: 423,
                height: 480,
                scene: "external-owner"
            });
            rows.push({
                tag: theme + "-reset",
                theme: theme,
                direction: Qt.LeftToRight,
                width: 423,
                height: 480,
                scene: "reset"
            });
        }
        return rows;
    }
    function capture(item, path) {
        waitForRendering(item);
        wait(20);
        let complete = false;
        let success = false;
        item.grabToImage(result => {
            success = result.saveToFile(path);
            complete = true;
        });
        tryVerify(() => complete, 3000);
        verify(success, path);
    }
    function test_capture(data) {
        const window = createTemporaryObject(harness, testCase, {
            visible: true,
            width: data.width,
            height: data.height,
            themeMode: data.theme,
            pageLayoutDirection: data.direction
        });
        verify(window !== null);
        tryCompare(window, "fixtureReady", true);
        tryVerify(() => window.page.validatedPreviewPath.length > 0);
        if (data.scene === "portrait")
            window.page.selectMonitor("HDMI-A-1");
        else if (data.scene === "disconnected")
            window.page.selectMonitor("DP-9");
        else if (data.scene === "conflict") {
            window.page.setFit(1);
            window.fixtureConfig.revisionToken = "18";
            tryCompare(window.page, "externalChangeWhileEditing", true);
        } else if (data.scene === "external-owner") {
            window.fixtureRuntime.status = "external-owner";
            window.fixtureRuntime.message = "Another hyprpaper instance is running. Its service and configuration were left unchanged.";
        } else if (data.scene === "reset") {
            findChild(window.page, "wallpaperResetDialog").open();
        }
        if (data.scene.startsWith("pair")) {
            if (data.scene === "pair-portrait")
                window.page.selectMonitor("HDMI-A-1");
            window.page.setMode(1);
            window.page.choosePath("/Pictures/Wallpapers/coast-day.png", "lightPath");
            window.page.choosePath("/Pictures/Wallpapers/coast-night.jpg", "darkPath");
            tryCompare(window.page, "validationPurpose", "");
            if (data.scene === "pair-appearance-unavailable") {
                window.fixtureConfig.effectiveAppearanceSupported = false;
                window.fixtureRuntime.status = "unavailable";
                window.fixtureRuntime.message = "Shared appearance is unavailable. Existing wallpaper is retained while paired switching is paused.";
            }
        }
        wait(60);
        const scroll = findChild(window.page, "wallpaperScrollView");
        const flick = scroll.contentItem;
        if (data.scene === "external-owner")
            flick.contentY = flick.contentHeight - flick.height;
        const scale = window.devicePixelRatio;
        const base = "/tmp/hyprshelld-wallpaper-" + data.tag + "-scale-" + scale;
        capture(window.contentItem, base + ".png");
        if (data.scene !== "reset" && data.scene !== "external-owner") {
            flick.contentY = Math.max(0, flick.contentHeight - flick.height);
            capture(window.contentItem, base + "-controls.png");
        }
        if (data.scene.startsWith("pair")) {
            const grid = findChild(window.page, "wallpaperAppearanceGrid");
            flick.contentY = grid.mapToItem(flick.contentItem, 0, 0).y - 18;
            capture(window.contentItem, base + "-images.png");
            if (data.width < 680) {
                const dark = findChild(window.page, "wallpaperDarkCard");
                flick.contentY = dark.mapToItem(flick.contentItem, 0, 0).y - 18;
                capture(window.contentItem, base + "-dark-image.png");
            }
        }
        window.destroy();
    }
    function cleanupTestCase() {
        ShellTheme.previewMode = "";
    }
}
