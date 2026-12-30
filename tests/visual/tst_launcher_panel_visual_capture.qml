pragma ComponentBehavior: Bound

import "." as Visual
import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "LauncherPanelVisualCapture"
    when: windowShown

    Component {
        id: harnessComponent

        Visual.LauncherPanelVisualHarness {}
    }

    function textItems(node, result) {
        const items = result || [];
        if (!node)
            return items;
        if (node.text !== undefined && node.textFormat !== undefined)
            items.push(node);
        const children = node.children || [];
        for (const child of children)
            textItems(child, items);
        return items;
    }

    function exactTextItem(node, expectedText) {
        const items = textItems(node);
        for (const item of items) {
            if (String(item.text) === expectedText)
                return item;
        }
        return null;
    }

    function matrixRows() {
        const rows = [];
        const scenes = [
            { name: "browse", width: 1120, height: 760 },
            { name: "browse", width: 760, height: 1120 },
            { name: "browse", width: 600, height: 700 },
            {
                name: "browse",
                width: 360,
                height: 420,
                edgeToEdgePanel: true
            },
            { name: "filtered", width: 1120, height: 760 },
            { name: "initializing", width: 600, height: 700 },
            { name: "empty", width: 600, height: 700 },
            { name: "favorite-empty", width: 600, height: 700 },
            { name: "category-empty", width: 600, height: 700 },
            { name: "degraded", width: 1120, height: 760 },
            { name: "unavailable", width: 600, height: 700 },
            { name: "querying", width: 1120, height: 760 },
            { name: "query-error", width: 1120, height: 760 },
            { name: "actions", width: 1120, height: 760 },
            { name: "actions-pending", width: 1120, height: 760 },
            { name: "actions-error", width: 1120, height: 760 },
            { name: "activating", width: 1120, height: 760 },
            { name: "activation-error", width: 1120, height: 760 }
        ];
        for (const theme of ["dark", "light"]) {
            for (const scene of scenes) {
                rows.push({
                    tag: "%1-%2-%3x%4-ltr"
                        .arg(scene.name)
                        .arg(theme)
                        .arg(scene.width)
                        .arg(scene.height),
                    scene: scene.name,
                    theme: theme,
                    width: scene.width,
                    height: scene.height,
                    edgeToEdgePanel: scene.edgeToEdgePanel === true,
                    direction: Qt.LeftToRight
                });
            }
            rows.push({
                tag: "browse-%1-1120x760-rtl".arg(theme),
                scene: "browse",
                theme: theme,
                width: 1120,
                height: 760,
                direction: Qt.RightToLeft
            });
            rows.push({
                tag: "browse-%1-600x700-rtl".arg(theme),
                scene: "browse",
                theme: theme,
                width: 600,
                height: 700,
                direction: Qt.RightToLeft
            });
            rows.push({
                tag: "degraded-%1-1120x760-rtl".arg(theme),
                scene: "degraded",
                theme: theme,
                width: 1120,
                height: 760,
                direction: Qt.RightToLeft
            });
            for (const borderWidth of [0, 5, 20]) {
                rows.push({
                    tag: "border-%1-%2-1120x760-ltr"
                        .arg(borderWidth)
                        .arg(theme),
                    scene: "browse",
                    theme: theme,
                    width: 1120,
                    height: 760,
                    shellBorderWidth: borderWidth,
                    direction: Qt.LeftToRight
                });
            }
            rows.push({
                tag: "border-20-constrained-%1-660x540-ltr".arg(theme),
                scene: "browse",
                theme: theme,
                width: 660,
                height: 540,
                edgeToEdgePanel: true,
                shellBorderWidth: 20,
                direction: Qt.LeftToRight
            });
        }
        return rows;
    }

    function test_captureMatrix_data() {
        return matrixRows();
    }

    function test_captureMatrix(data) {
        const output = "/tmp/hyprshelld-launcher-%1.png".arg(data.tag);
        const window = createTemporaryObject(
            harnessComponent,
            testCase,
            {
                sceneName: data.scene,
                themeMode: data.theme,
                launcherLayoutDirection: data.direction,
                edgeToEdgePanel: data.edgeToEdgePanel === true,
                shellBorderWidth: data.shellBorderWidth === undefined
                    ? 1 : data.shellBorderWidth,
                width: data.width,
                height: data.height,
                visible: true
            }
        );
        verify(window !== null, data.tag);
        tryCompare(window, "fixtureReady", true, 5000);
        const panel = window.panelItem;
        verify(panel !== null);
        compare(panel.animationsEnabled, false);
        compare(panel.layoutDirection, data.direction);
        compare(panel.compact, panel.renderedBodyWidth < 640);
        compare(panel.shortLayout, panel.renderedBodyHeight < 520);
        compare(ShellTheme.effectiveMode, data.theme);
        compare(
            ShellTheme.primaryContainerForeground,
            ShellTheme.colorFor(data.theme, "onPrimaryContainer")
        );
        compare(
            ShellTheme.warningContainerForeground,
            ShellTheme.colorFor(data.theme, "onWarningContainer")
        );
        if (data.edgeToEdgePanel === true) {
            compare(panel.width, data.width);
            compare(panel.height, data.height);
        }

        const expectedBorderWidth = data.shellBorderWidth === undefined
            ? 1 : data.shellBorderWidth;
        const borderFrame = window.findByObjectName(
            panel,
            "launcherBorderFrame"
        );
        const panelBody = window.findByObjectName(panel, "launcherBody");
        const panelContent = window.findByObjectName(
            panel,
            "launcherContent"
        );
        verify(borderFrame !== null);
        verify(panelBody !== null);
        verify(panelContent !== null);
        compare(panel.renderedBorderWidth, expectedBorderWidth);
        compare(panelBody.x, expectedBorderWidth);
        compare(panelBody.y, expectedBorderWidth);
        compare(
            panelBody.width,
            Math.max(0, panel.width - expectedBorderWidth * 2)
        );
        compare(
            panelBody.height,
            Math.max(0, panel.height - expectedBorderWidth * 2)
        );
        compare(
            panelContent.x,
            panel.compact ? 12 : 20
        );
        compare(
            panelContent.y,
            panel.compact ? 12 : 20
        );
        compare(borderFrame.visible, expectedBorderWidth > 0);
        compare(borderFrame.color, ShellTheme.shellBorder);
        compare(
            panel.renderedOuterCornerRadius,
            panel.renderedBodyCornerRadius + expectedBorderWidth
        );

        const picker = window.findByObjectName(
            panel,
            "launcherCategoryPicker"
        );
        const grid = window.findByObjectName(
            panel,
            "launcherApplicationGrid"
        );
        verify(picker !== null);
        verify(grid !== null);
        if (panel.applicationModel.length > 0) {
            const selectedTile = window.findByObjectName(
                panel,
                "launcherApplication-" + panel.selectedDesktopId
            );
            const selectedName = exactTextItem(
                selectedTile,
                String(panel.applicationModel[0].name)
            );
            verify(selectedName !== null);
            compare(
                selectedName.color,
                ShellTheme.primaryContainerForeground
            );
        }
        const pickerOrigin = picker.mapToItem(panel, 0, 0);
        const gridOrigin = grid.mapToItem(panel, 0, 0);
        if (!panel.compact && data.direction === Qt.RightToLeft) {
            verify(pickerOrigin.x > gridOrigin.x);
            compare(pickerOrigin.x, gridOrigin.x + grid.width + 12);
        } else if (!panel.compact) {
            verify(pickerOrigin.x < gridOrigin.x);
            compare(gridOrigin.x, pickerOrigin.x + picker.width + 12);
        }

        if (data.scene === "actions"
                || data.scene === "actions-pending"
                || data.scene === "actions-error") {
            const drawer = window.findByObjectName(
                panel,
                "launcherActionDrawer"
            );
            verify(drawer !== null);
            panel.focusApplications();
            keyClick(Qt.Key_F10, Qt.ShiftModifier);
            tryCompare(drawer, "expanded", true);
            if (data.scene === "actions-pending") {
                compare(
                    window.findByObjectName(
                        panel,
                        "launcherActionProgress"
                    ).visible,
                    true
                );
            } else if (data.scene === "actions-error") {
                verify(drawer.errorText.length > 0);
            }
        } else if (data.scene === "initializing"
                || data.scene === "unavailable") {
            compare(
                window.findByObjectName(panel, "launcherStatusPane").visible,
                true
            );
        } else if (data.scene === "empty"
                || data.scene === "favorite-empty"
                || data.scene === "category-empty") {
            compare(
                window.findByObjectName(panel, "launcherEmptyState").visible,
                true
            );
        } else if (data.scene === "degraded") {
            const banner = window.findByObjectName(
                panel,
                "launcherStatusBanner"
            );
            compare(banner.visible, true);
            const warningCopy = textItems(banner).filter(item =>
                String(item.text).startsWith(
                    "Showing the last available catalog."
                )
            );
            compare(warningCopy.length, 1);
            compare(
                warningCopy[0].color,
                ShellTheme.warningContainerForeground
            );
            const retry = window.findByObjectName(
                panel,
                "launcherRetryButton"
            );
            verify(retry !== null);
            compare(
                retry.contentItem.color,
                ShellTheme.warningContainerForeground
            );
            if (data.direction === Qt.RightToLeft) {
                const retryOrigin = retry.mapToItem(panel, 0, 0);
                verify(retryOrigin.x < panel.width / 2);
            }
        } else if (data.scene === "querying") {
            tryCompare(
                window.findByObjectName(panel, "launcherQueryProgress"),
                "visible", true
            );
        } else if (data.scene === "query-error") {
            compare(
                window.findByObjectName(panel, "launcherQueryAlert").visible,
                true
            );
        } else if (data.scene === "activation-error") {
            compare(
                window.findByObjectName(
                    panel,
                    "launcherActivationAlert"
                ).visible,
                true
            );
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
