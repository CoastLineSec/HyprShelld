pragma ComponentBehavior: Bound

import "." as Visual
import QtQuick
import QtTest
import HyprShelld.UI as UI

TestCase {
    id: testCase

    name: "LauncherSettingsVisualCapture"
    when: windowShown

    Component {
        id: harnessComponent

        Visual.LauncherSettingsVisualHarness {}
    }

    function matrixRows() {
        const rows = [];
        for (const theme of ["dark", "light"]) {
            rows.push({
                tag: "ready-%1-wide-ltr".arg(theme),
                scene: "ready",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "ready-%1-portrait-ltr".arg(theme),
                scene: "ready",
                theme: theme,
                width: 820,
                height: 1120,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "ready-%1-compact-ltr".arg(theme),
                scene: "ready",
                theme: theme,
                width: 620,
                height: 760,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "ready-%1-wide-rtl".arg(theme),
                scene: "ready",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.RightToLeft
            });
            rows.push({
                tag: "conflict-%1-wide-ltr".arg(theme),
                scene: "conflict",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "offline-%1-wide-ltr".arg(theme),
                scene: "offline",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.LeftToRight
            });
        }
        return rows;
    }

    function test_captureMatrix_data() {
        return matrixRows();
    }

    function test_captureMatrix(data) {
        const output = "/tmp/hyprshelld-launcher-settings-%1.png"
            .arg(data.tag);
        const window = createTemporaryObject(
            harnessComponent,
            testCase,
            {
                sceneName: data.scene,
                themeMode: data.theme,
                pageLayoutDirection: data.direction,
                width: data.width,
                height: data.height,
                visible: true
            }
        );
        verify(window !== null, data.tag);
        tryCompare(window, "fixtureReady", true, 5000);
        const page = window.pageItem;
        verify(page !== null);
        compare(page.compact, data.width < 760);
        compare(page.layoutDirection, data.direction);
        compare(UI.ShellTheme.effectiveMode, data.theme);
        verify(window.findByObjectName(
            page,
            "launcherSettingsPreview"
        ) !== null);
        const sharedBorderCard = window.findByObjectName(
            page,
            "launcherSharedBorderCard"
        );
        const sharedBorderSwatch = window.findByObjectName(
            page,
            "launcherSharedBorderSwatch"
        );
        const sharedBorderStatus = window.findByObjectName(
            page,
            "launcherSharedBorderStatus"
        );
        verify(sharedBorderCard !== null);
        verify(sharedBorderSwatch !== null);
        verify(sharedBorderStatus !== null);
        compare(sharedBorderSwatch.color, UI.ShellTheme.shellBorder);
        compare(
            sharedBorderStatus.text,
            data.scene === "degraded"
                ? "On · 5 px · Theme color"
                : "On · 1 px · Theme color"
        );

        if (data.scene === "conflict") {
            tryCompare(page, "externalChangeWhileEditing", true);
            compare(window.findByObjectName(
                page,
                "launcherExternalChangeBanner"
            ).visible, true);
        } else if (data.scene === "offline") {
            compare(page.catalogUsable, false);
            compare(window.findByObjectName(
                page,
                "launcherCatalogStatus"
            ).visible, true);
        } else {
            tryCompare(page, "fullCatalogObserved", true);
            compare(page.missingFavoriteCount, 1);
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
        UI.ShellTheme.previewMode = "";
    }
}
