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
            rows.push({
                tag: "experience-%1-wide-ltr".arg(theme),
                scene: "experience",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "experience-full-%1-wide-ltr".arg(theme),
                scene: "experience-full",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "files-%1-compact-ltr".arg(theme),
                scene: "files",
                theme: theme,
                width: 620,
                height: 760,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "files-indexing-%1-wide-ltr".arg(theme),
                scene: "files-indexing",
                theme: theme,
                width: 1120,
                height: 900,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "files-indexing-%1-compact-ltr".arg(theme),
                scene: "files-indexing-compact",
                theme: theme,
                width: 620,
                height: 760,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "files-indexing-metadata-%1-wide-ltr".arg(theme),
                scene: "files-indexing-metadata",
                theme: theme,
                width: 1120,
                height: 900,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "files-indexing-metadata-%1-compact-ltr".arg(theme),
                scene: "files-indexing-metadata-compact",
                theme: theme,
                width: 620,
                height: 760,
                direction: Qt.LeftToRight
            });
            rows.push({
                tag: "web-%1-wide-ltr".arg(theme),
                scene: "web",
                theme: theme,
                width: 1120,
                height: 820,
                direction: Qt.LeftToRight
            });
        }
        for (const state of [
                "off", "needs-folders", "building", "ready", "updating",
                "changes-delayed", "partial", "failed", "deleting",
                "unavailable"
            ]) {
            rows.push({
                tag: "files-%1-dark-wide-ltr".arg(state),
                scene: "files-" + state,
                theme: "dark",
                width: 1120,
                height: 900,
                direction: Qt.LeftToRight
            });
        }
        rows.push({
            tag: "files-partial-light-wide-rtl",
            scene: "files-partial",
            theme: "light",
            width: 1120,
            height: 900,
            direction: Qt.RightToLeft
        });
        rows.push({
            tag: "files-delete-confirm-dark-compact-ltr",
            scene: "files-delete-confirm",
            theme: "dark",
            width: 620,
            height: 760,
            direction: Qt.LeftToRight
        });
        rows.push({
            tag: "files-building-dark-wide-ltr-motion",
            scene: "files-building",
            theme: "dark",
            width: 1120,
            height: 900,
            direction: Qt.LeftToRight,
            motionEnabled: true
        });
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
                reducedMotion: data.motionEnabled !== true,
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
        compare(page.animationsEnabled, data.motionEnabled === true);
        compare(UI.ShellTheme.effectiveMode, data.theme);
        compare(page.currentSection,
            data.scene === "experience"
                || data.scene === "experience-full" ? "experience"
            : data.scene === "files" || data.scene.startsWith("files-")
                ? "files"
            : data.scene === "web" ? "web" : "applications");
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

        if (data.scene === "files"
                || data.scene.startsWith("files-")) {
            const lifecycle = findChild(
                page, "searchdFilesystemLifecycleCard"
            );
            const pulseAnimation = findChild(
                page, "searchdFilesystemPulseAnimation"
            );
            verify(lifecycle !== null);
            verify(pulseAnimation !== null);
            compare(lifecycle.normalizedStatus,
                data.scene === "files"
                    || data.scene === "files-delete-confirm"
                    || data.scene.startsWith("files-indexing")
                    ? "ready" : data.scene.slice(6));
            compare(lifecycle.resultsEnabled,
                ["ready", "changes-delayed", "partial"].includes(
                    lifecycle.normalizedStatus
                ));
            compare(
                pulseAnimation.running,
                data.motionEnabled === true && lifecycle.lifecycleBusy
            );
            if (data.scene.startsWith("files-indexing")) {
                compare(findChild(page,
                    "searchdFilesystemMetricValue-content-files").text,
                    "7421");
                compare(findChild(page,
                    "searchdFilesystemMetricValue-metadata-files").text,
                    "3814");
                compare(lifecycle.rootHealthDiagnostics.length, 2);
            }
            if (data.scene === "files-delete-confirm") {
                const dialog = findChild(
                    page, "searchdFilesystemDeleteDialog"
                );
                const background = findChild(
                    page, "searchdFilesystemDeleteDialogBackground"
                );
                verify(dialog !== null);
                compare(dialog.opened, true);
                verify(background !== null);
                compare(background.color, UI.ShellTheme.card);
            }
            if (data.scene.startsWith("files-indexing")) {
                const privacy = findChild(
                    page, "searchdFilesystemContentPrivacyCard"
                );
                const content = findChild(
                    page, "searchdFilesystemContentCard"
                );
                const details = findChild(
                    page, "searchdFilesystemDocumentDetailsCard"
                );
                const size = findChild(
                    page,
                    "searchdFilesystemMaximumExtractedInputSizeMiB"
                );
                const metadata = findChild(
                    page, "searchdFilesystemMetadataCard"
                );
                const mediaAllowlist = findChild(
                    page, "searchdFilesystemMediaMetadataAllowlist"
                );
                verify(privacy !== null);
                verify(content !== null);
                verify(details !== null);
                verify(size !== null);
                verify(metadata !== null);
                verify(mediaAllowlist !== null);
                compare(size.currentText, "10 MiB per file");
                verify(mediaAllowlist.text.includes(".jpg, .jpeg"));
                verify(mediaAllowlist.text.includes(".mkv, .webm"));
                verify(content.width <= lifecycle.width);
                verify(details.width <= lifecycle.width);
                verify(metadata.width <= lifecycle.width);
            }
        }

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

        const captureItem = data.scene === "files-delete-confirm"
            ? window.contentItem : window.renderedItem;
        waitForRendering(captureItem);
        wait(20);
        let complete = false;
        let saved = false;
        captureItem.grabToImage(result => {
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
