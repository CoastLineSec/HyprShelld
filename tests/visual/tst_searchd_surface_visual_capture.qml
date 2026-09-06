pragma ComponentBehavior: Bound

import "." as Visual
import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "SearchdSurfaceVisualCapture"
    when: windowShown

    Component {
        id: harnessComponent

        Visual.SearchdSurfaceVisualHarness {}
    }

    function matrixRows() {
        const rows = [];
        for (const theme of ["dark", "light"]) {
            for (const source of [
                "applications",
                "applications-disabled",
                "files",
                "folders",
                "settings",
                "web"
            ]) {
                rows.push({
                    tag: "full-%1-%2-wide".arg(source).arg(theme),
                    mode: "full-launcher",
                    scene: source,
                    theme: theme,
                    width: 1120,
                    height: 760,
                    direction: Qt.LeftToRight,
                    borderWidth: 1
                });
            }
            rows.push({
                tag: "full-files-%1-compact".arg(theme),
                mode: "full-launcher",
                scene: "files",
                theme: theme,
                width: 600,
                height: 700,
                direction: Qt.LeftToRight,
                borderWidth: 5
            });
            rows.push({
                tag: "full-folders-%1-portrait".arg(theme),
                mode: "full-launcher",
                scene: "folders",
                theme: theme,
                width: 760,
                height: 1120,
                direction: Qt.LeftToRight,
                borderWidth: 1
            });
            rows.push({
                tag: "full-files-%1-wide-rtl".arg(theme),
                mode: "full-launcher",
                scene: "files",
                theme: theme,
                width: 1120,
                height: 760,
                direction: Qt.RightToLeft,
                borderWidth: 1
            });
            rows.push({
                tag: "full-activation-failure-%1-wide".arg(theme),
                mode: "full-launcher",
                scene: "activation-failure",
                theme: theme,
                width: 1120,
                height: 760,
                direction: Qt.LeftToRight,
                borderWidth: 1
            });
            rows.push({
                tag: "full-applications-%1-wide-motion".arg(theme),
                mode: "full-launcher",
                scene: "applications",
                theme: theme,
                width: 1120,
                height: 760,
                direction: Qt.LeftToRight,
                borderWidth: 1,
                motionEnabled: true
            });
            for (const scene of [
                "results",
                "empty",
                "provider-failure",
                "activation-failure"
            ]) {
                rows.push({
                    tag: "bar-%1-%2-wide".arg(scene).arg(theme),
                    mode: "search-bar",
                    scene: scene,
                    theme: theme,
                    width: 760,
                    height: 540,
                    direction: Qt.LeftToRight,
                    borderWidth: 1
                });
            }
            rows.push({
                tag: "bar-results-%1-portrait".arg(theme),
                mode: "search-bar",
                scene: "results",
                theme: theme,
                width: 540,
                height: 760,
                direction: Qt.LeftToRight,
                borderWidth: 1
            });
            rows.push({
                tag: "bar-results-%1-wide-motion".arg(theme),
                mode: "search-bar",
                scene: "results",
                theme: theme,
                width: 760,
                height: 540,
                direction: Qt.LeftToRight,
                borderWidth: 1,
                motionEnabled: true
            });
            rows.push({
                tag: "bar-results-%1-360x420-rtl".arg(theme),
                mode: "search-bar",
                scene: "results",
                theme: theme,
                width: 360,
                height: 420,
                direction: Qt.RightToLeft,
                borderWidth: 5,
                edgeToEdge: true
            });
        }
        return rows;
    }

    function test_captureMatrix_data() {
        return matrixRows();
    }

    function test_captureMatrix(data) {
        const output = "/tmp/hyprshelld-searchd-%1.png".arg(data.tag);
        const window = createTemporaryObject(
            harnessComponent,
            testCase,
            {
                surfaceMode: data.mode,
                sceneName: data.scene,
                themeMode: data.theme,
                surfaceLayoutDirection: data.direction,
                edgeToEdgePanel: data.edgeToEdge === true,
                shellBorderWidth: data.borderWidth,
                reducedMotion: data.motionEnabled !== true,
                width: data.width,
                height: data.height,
                visible: true
            }
        );
        verify(window !== null, data.tag);
        tryCompare(window, "fixtureReady", true, 5000);
        tryVerify(() => window.panelItem !== null, 5000);

        const panel = window.panelItem;
        compare(panel.layoutDirection, data.direction);
        compare(panel.animationsEnabled, data.motionEnabled === true);
        compare(panel.renderedBorderWidth, data.borderWidth);
        compare(ShellTheme.effectiveMode, data.theme);

        if (data.mode === "full-launcher") {
            const expectedSource = window.fullSourceId();
            const sourcePicker = window.findByObjectName(
                panel,
                "searchSourcePicker"
            );
            verify(sourcePicker !== null);
            compare(sourcePicker.sourceIds, [
                "applications",
                "files",
                "folders",
                "settings",
                "web"
            ]);
            compare(panel.selectedSourceId, expectedSource);
            compare(
                window.findByObjectName(panel, "launcherApplicationGrid").visible,
                expectedSource === "applications"
                    && data.scene !== "applications-disabled"
            );
            const resultList = window.findByObjectName(
                panel,
                "searchResultList-" + expectedSource
            );
            verify(resultList !== null);
            compare(resultList.visible, expectedSource !== "applications");
            if (data.scene === "activation-failure") {
                compare(window.findByObjectName(
                    panel,
                    "launcherActivationAlert"
                ).visible, true);
            }
        } else {
            compare(panel.providerOrder, [
                "applications",
                "files",
                "folders",
                "web"
            ]);
            compare(
                window.findByObjectName(
                    panel,
                    "searchResultSection-settings"
                ),
                null
            );
            if (data.scene !== "empty") {
                const applications = window.findByObjectName(
                    panel,
                    "searchResultSection-applications"
                );
                const files = window.findByObjectName(
                    panel,
                    "searchResultSection-files"
                );
                const folders = window.findByObjectName(
                    panel,
                    "searchResultSection-folders"
                );
                const web = window.findByObjectName(
                    panel,
                    "searchResultSection-web"
                );
                verify(applications.y < files.y);
                verify(files.y < folders.y);
                verify(folders.y < web.y);
                compare(web.maxRows, 1);
            }
            if (data.scene === "activation-failure") {
                compare(window.findByObjectName(
                    panel,
                    "searchBarActivationAlert"
                ).visible, true);
            }
        }

        waitForRendering(window.renderedItem);
        wait(20);
        let complete = false;
        let saved = false;
        window.renderedItem.grabToImage(result => {
            saved = result.saveToFile(output);
            complete = true;
        });
        tryVerify(() => complete, 5000);
        verify(saved, output);
        window.destroy();
    }

    function cleanupTestCase() {
        ShellTheme.previewMode = "";
    }
}
