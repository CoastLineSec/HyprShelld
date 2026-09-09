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
                        tag: theme + "-built-in-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                        theme: theme,
                        direction: direction,
                        width: compact ? 423 : 850,
                        height: compact ? 480 : 900,
                        scene: "built-in"
                    });
                    rows.push({
                        tag: theme + "-pair-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                        theme: theme,
                        direction: direction,
                        width: compact ? 423 : 850,
                        height: compact ? 480 : 900,
                        scene: "pair"
                    });
                    rows.push({
                        tag: theme + "-library-pair-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                        theme: theme,
                        direction: direction,
                        width: compact ? 423 : 850,
                        height: compact ? 480 : 900,
                        scene: "library-pair"
                    });
                    rows.push({
                        tag: theme + "-transitions-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                        theme: theme,
                        direction: direction,
                        width: compact ? 423 : 850,
                        height: compact ? 480 : 900,
                        scene: "transitions"
                    });
                    for (const scene of ["rotation-interval", "rotation-daily"]) {
                        rows.push({
                            tag: theme + "-" + scene + "-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"),
                            theme: theme,
                            direction: direction,
                            width: compact ? 423 : 850,
                            height: compact ? 480 : 900,
                            scene: scene
                        });
                    }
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
            for (const scene of ["transitions-none", "transitions-disabled", "transitions-fallback"]) {
                rows.push({
                    tag: theme + "-" + scene,
                    theme: theme,
                    direction: Qt.RightToLeft,
                    width: 423,
                    height: 480,
                    scene: scene
                });
            }
            for (const scene of ["rotation-paused", "rotation-stopped", "rotation-failed", "rotation-empty"]) {
                rows.push({
                    tag: theme + "-" + scene,
                    theme: theme,
                    direction: Qt.RightToLeft,
                    width: 423,
                    height: 480,
                    scene: scene
                });
            }
            for (const scene of ["library-single", "library-portrait", "library-no-folders", "library-empty", "library-loading", "library-error"]) {
                const compact = !["library-single", "library-portrait"].includes(scene);
                rows.push({
                    tag: theme + "-" + scene,
                    theme: theme,
                    direction: compact ? Qt.RightToLeft : Qt.LeftToRight,
                    width: compact ? 423 : 850,
                    height: compact ? 480 : 900,
                    scene: scene
                });
            }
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
        if (data.scene.startsWith("pair") || data.scene === "library-pair" || data.scene === "library-portrait") {
            if (data.scene === "pair-portrait" || data.scene === "library-portrait")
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
        if (data.scene.startsWith("library") && data.scene !== "library-no-folders") {
            window.populateLibrary();
            if (window.page.selectedPaired)
                window.page.chooseLibraryTarget("darkPath");
            if (["library-empty", "library-loading", "library-error"].includes(data.scene)) {
                window.fixtureLibrary.entries = [];
                window.fixtureLibrary.totalCount = 0;
                window.fixtureLibrary.pageCount = 0;
                window.fixtureLibrary.busy = data.scene === "library-loading";
                window.fixtureLibrary.errorMessage = data.scene === "library-error" ? "This folder is not accessible. Check its permissions or choose a different folder, then refresh." : "";
            }
        }
        if (data.scene.startsWith("transitions")) {
            window.page.setTransition("effect", data.scene === "transitions-none" ? "none" : "slide");
            window.page.setTransition("direction", "right");
            window.page.setTransition("durationMs", 750);
            if (data.scene === "transitions-disabled")
                window.page.animationsEnabled = false;
            if (data.scene === "transitions-fallback")
                window.fixtureRuntime.transitionMessage = "Wallpaper changes without animation because the managed wallpaper layer rules are unavailable.";
            tryCompare(findChild(window.page, "wallpaperTransitionPreview"), "ready", true);
        }
        if (data.scene.startsWith("rotation-")) {
            const settings = JSON.parse(JSON.stringify(window.fixtureConfig.wallpaperSettings));
            const paused = data.scene === "rotation-paused";
            const stopped = data.scene === "rotation-stopped";
            const failed = data.scene === "rotation-failed";
            const empty = data.scene === "rotation-empty";
            const daily = data.scene === "rotation-daily";
            settings.folders = ["/Pictures/Wallpapers", "/Pictures/Quiet places 漢字"];
            settings.default.mode = "rotation";
            settings.default.rotation = {
                folder: "/Pictures/Wallpapers",
                schedule: daily ? "daily" : "interval",
                intervalMinutes: 5,
                dailyTime: "09:00",
                paused: paused
            };
            window.fixtureRuntime.available = !stopped;
            window.fixtureRuntime.rotations = stopped ? [] : [{
                name: "",
                path: "/Pictures/Wallpapers/coast.png",
                paused: paused,
                status: paused ? "paused" : failed ? "failed" : empty ? "empty" : "ready",
                message: failed ? "This folder is not accessible. The existing wallpaper is retained; reconnect it and Retry." : empty ? "No visible PNG/JPEG files were found. The existing wallpaper is retained." : "",
                nextChange: paused || failed || empty ? "" : "2026-09-10T09:00:00-04:00"
            }];
            window.fixtureRuntime.status = stopped ? "shell-stopped" : failed || empty ? "partial" : "ready";
            window.fixtureRuntime.message = stopped ? "The shell is stopped. Choices can be saved without starting wallpaper." : "Saved wallpaper requests were accepted by hyprpaper.";
            window.fixtureConfig.wallpaperSettings = settings;
            window.page.loadCurrent();
            tryCompare(window.page, "selectedRotating", true);
            tryCompare(window.page, "draftDirty", false);
            tryCompare(window.page, "validationPurpose", "");
            const previous = findChild(window.page, "wallpaperRotationPreviousButton");
            compare(previous.enabled, !stopped && !failed && !empty);
            compare(findChild(window.page, "wallpaperRotationPauseButton").text, paused ? "Resume" : "Pause");
        }
        if (data.scene === "built-in") {
            window.fixtureRuntime.builtInLightPath = "/usr/share/hyprshelld/wallpaper/backgrounds/quiet-peaks-light.png";
            window.fixtureRuntime.builtInDarkPath = "/usr/share/hyprshelld/wallpaper/backgrounds/quiet-peaks-dark.png";
            window.page.requestPreview();
            tryCompare(window.page, "validationPurpose", "");
            window.page.useBuiltInPair();
            tryCompare(window.page, "validationPurpose", "");
            const grid = findChild(window.page, "wallpaperBuiltInGrid");
            const readyPreviews = [];
            for (const variant of grid.children) {
                for (const name of ["wallpaperBuiltInLightPreview", "wallpaperBuiltInDarkPreview"]) {
                    const preview = findChild(variant, name);
                    if (preview) {
                        tryCompare(preview, "imageStatus", Image.Ready);
                        readyPreviews.push(name);
                    }
                }
            }
            compare(readyPreviews.sort(), ["wallpaperBuiltInDarkPreview", "wallpaperBuiltInLightPreview"]);
            compare(window.page.draft.default.mode, "appearance");
            compare(window.page.draft.default.lightPath, window.fixtureRuntime.builtInLightPath);
            compare(window.page.draft.default.darkPath, window.fixtureRuntime.builtInDarkPath);
            compare(window.fixtureConfig.wallpaperSettings.default.path, "/Pictures/Wallpapers/coast.png");
        }
        wait(60);
        const scroll = findChild(window.page, "wallpaperScrollView");
        const flick = scroll.contentItem;
        if (data.scene === "external-owner")
            flick.contentY = flick.contentHeight - flick.height;
        if (data.scene.startsWith("library")) {
            const library = findChild(window.page, "wallpaperLibraryCard");
            flick.contentY = library.mapToItem(flick.contentItem, 0, 0).y - 18;
        }
        if (data.scene === "built-in") {
            const card = findChild(window.page, "wallpaperBuiltInCard");
            flick.contentY = card.mapToItem(flick.contentItem, 0, 0).y - 18;
        }
        if (data.scene.startsWith("rotation-")) {
            const card = findChild(window.page, "wallpaperRotationCard");
            verify(card.visible);
            flick.contentY = card.mapToItem(flick.contentItem, 0, 0).y - 18;
        }
        const scale = window.devicePixelRatio;
        if (data.scene.startsWith("transitions")) {
            const card = findChild(window.page, "wallpaperTransitionCard");
            flick.contentY = card.mapToItem(flick.contentItem, 0, 0).y - 18;
        }
        const base = "/tmp/hyprshelld-wallpaper-" + data.tag + "-scale-" + scale;
        capture(window.contentItem, base + ".png");
        if (data.scene.startsWith("rotation-")) {
            const schedule = findChild(window.page, "wallpaperRotationScheduleSelector");
            flick.contentY = Math.max(0, schedule.mapToItem(flick.contentItem, 0, 0).y - 100);
            capture(window.contentItem, base + "-schedule.png");
            const status = findChild(window.page, "wallpaperRotationStatus");
            flick.contentY = Math.max(0, status.mapToItem(flick.contentItem, 0, 0).y - 18);
            capture(window.contentItem, base + "-rotation-actions.png");
        }
        if (data.scene === "built-in" && data.width < 680) {
            const button = findChild(window.page, "wallpaperUseBuiltInPairButton");
            flick.contentY = Math.max(0, button.mapToItem(flick.contentItem, 0, 0).y - flick.height + 120);
            capture(window.contentItem, base + "-pair-action.png");
        }
        if (data.scene.startsWith("transitions")) {
            const effect = findChild(window.page, "wallpaperTransitionEffectSelector");
            flick.contentY = effect.mapToItem(flick.contentItem, 0, 0).y - 18;
            capture(window.contentItem, base + "-transition-controls.png");
        }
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
        if (data.scene.startsWith("library") && window.fixtureLibrary.entries.length > 0) {
            const grid = findChild(window.page, "wallpaperLibraryGrid");
            flick.contentY = grid.mapToItem(flick.contentItem, 0, 0).y - 70;
            capture(window.contentItem, base + "-thumbnails.png");
        }
        window.destroy();
    }
    function cleanupTestCase() {
        ShellTheme.previewMode = "";
    }
}
