import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.Client
import HyprShelld.UI

TestCase {
    name: "SharedQmlModules"
    when: windowShown

    Component {
        id: controlComponent

        BarHeightControl {
            value: 40
            minimumValue: ConfigClient.minimumBarHeight
            maximumValue: ConfigClient.maximumBarHeight
            defaultValue: ConfigClient.defaultBarHeight
        }
    }

    Component {
        id: barComponent

        Bar {
            width: 800
            barHeight: 40
            shellBorderEnabled: true
            shellBorderWidth: 1
            shellBorderRadius: 15
            screenName: "DP-2"
            configurationAvailable: true
            animationsEnabled: false
        }
    }

    Component {
        id: startSlotComponent

        Item {
            objectName: "testStartComponent"
            implicitWidth: 48
            implicitHeight: 40
        }
    }

    Component {
        id: centerSlotComponent

        Item {
            objectName: "testCenterComponent"
            implicitWidth: 56
            implicitHeight: 40
        }
    }

    Component {
        id: endSlotComponent

        Item {
            objectName: "testEndComponent"
            implicitWidth: 600
            implicitHeight: 40
        }
    }

    Component {
        id: barWindowComponent

        Window {
            width: 800
            height: 100
            visible: true

            property alias bar: testBar

            Bar {
                id: testBar

                anchors {
                    left: parent.left
                    right: parent.right
                    top: parent.top
                }
                barHeight: 40
                shellBorderEnabled: true
                shellBorderWidth: 1
                shellBorderRadius: 15
                screenName: "DP-2"
                configurationAvailable: true
                animationsEnabled: false
                startComponent: startSlotComponent
                centerComponent: centerSlotComponent
                endComponent: endSlotComponent
            }
        }
    }

    function test_clientConstants() {
        compare(ConfigClient.minimumBarHeight, 24);
        compare(ConfigClient.maximumBarHeight, 96);
        compare(ConfigClient.defaultBarHeight, 46);
    }

    function test_controlInstantiation() {
        const control = createTemporaryObject(controlComponent, this);
        verify(control !== null);
        compare(control.value, 40);
        compare(control.minimumValue, 24);
        compare(control.maximumValue, 96);
        compare(control.defaultValue, 46);
        compare(control.busy, false);
        compare(control.errorText, "");
        compare(control.previewValue, 40);
        compare(control.adjusting, false);

        const slider = findChild(control, "barHeightSlider");
        verify(slider !== null);
        slider.value = 64;
        compare(control.previewValue, 64);
    }

    function test_barFollowsConfiguredHeight() {
        const bar = createTemporaryObject(barComponent, this);
        verify(bar !== null);
        compare(bar.height, 42);
        compare(bar.cornerRadius, 15);

        bar.barHeight = 24;
        compare(bar.height, 26);
        compare(bar.cornerRadius, 12);

        bar.barHeight = 96;
        compare(bar.height, 98);
        compare(bar.cornerRadius, 15);
    }

    function test_barRendersSharedBorderOutsideBodyGeometry() {
        const bar = createTemporaryObject(barComponent, this);
        verify(bar !== null);
        const borderFrame = findChild(bar, "barBorderFrame");
        const background = findChild(bar, "barBackground");
        const statusIndicator = findChild(
            bar,
            "configurationStatusIndicator"
        );
        verify(borderFrame !== null);
        verify(background !== null);
        verify(statusIndicator !== null);

        compare(bar.height, 42);
        compare(bar.implicitHeight, 42);
        compare(bar.renderedBorderWidth, 1);
        compare(bar.renderedCornerRadius, 15);
        compare(bar.renderedOuterCornerRadius, 16);
        compare(borderFrame.radius, 16);
        compare(background.x, 1);
        compare(background.y, 1);
        compare(background.width, 798);
        compare(background.height, 40);
        compare(background.border.width, 0);
        compare(background.radius, 15);
        compare(statusIndicator.x, 14);

        bar.shellBorderWidth = 20;
        bar.shellBorderRadius = 20;
        compare(bar.renderedBorderWidth, 20);
        compare(bar.renderedCornerRadius, 20);
        compare(bar.renderedOuterCornerRadius, 40);
        compare(borderFrame.radius, 40);
        compare(background.x, 20);
        compare(background.y, 20);
        compare(background.width, 760);
        compare(background.height, 40);
        compare(background.border.width, 0);
        compare(background.radius, 20);
        compare(statusIndicator.x, 14);
        compare(bar.height, 80);

        bar.barHeight = 24;
        compare(bar.renderedCornerRadius, 12);
        compare(bar.renderedOuterCornerRadius, 32);
        compare(borderFrame.radius, 32);
        compare(background.radius, 12);
        compare(background.height, 24);
        compare(statusIndicator.x, 14);
        compare(bar.height, 64);

        bar.shellBorderEnabled = false;
        compare(bar.renderedBorderWidth, 0);
        compare(background.x, 0);
        compare(background.y, 0);
        compare(background.width, 800);
        compare(background.height, 24);
        compare(background.border.width, 0);
        compare(bar.renderedCornerRadius, 12);
        compare(bar.renderedOuterCornerRadius, 12);
        compare(background.radius, 12);
        compare(statusIndicator.x, 14);
        compare(bar.height, 24);
    }

    function test_connectedBarKeepsItsControlsAndPaintsFlatChrome() {
        const window = createTemporaryObject(barWindowComponent, this);
        verify(window !== null);
        const bar = window.bar;
        tryCompare(bar, "width", 800);
        const outer = findChild(bar, "barBorderFrame");
        const body = findChild(bar, "barBackground");
        const slot = findChild(bar, "barCenterComponentSlot");
        tryVerify(() => slot.item !== null);
        const originalSlot = slot.item;
        const originalCenter = slot.x + slot.width / 2;

        bar.connectedFrameEnabled = true;
        compare(bar.implicitHeight, 42);
        compare(outer.visible, true);
        compare(outer.radius, 0);
        compare(outer.color, FrameGeometry.surfaceColor);
        compare(outer.color.a, 1);
        compare(body.color.a, 0);
        compare(slot.item, originalSlot);
        compare(slot.x + slot.width / 2, originalCenter);

        bar.shellBorderEnabled = false;
        compare(bar.implicitHeight, 40);
        compare(outer.visible, true);
        bar.connectedFrameEnabled = false;
        compare(outer.visible, false);
        compare(body.color, ShellTheme.floating);
        tryCompare(body, "radius", 15);
    }

    function test_barAttachedGeometrySquaresOnlyTheTopCorners() {
        const bar = createTemporaryObject(barComponent, this);
        verify(bar !== null);
        const borderFrame = findChild(bar, "barBorderFrame");
        const background = findChild(bar, "barBackground");
        verify(borderFrame !== null);
        verify(background !== null);

        compare(bar.attachedToTopEdge, false);
        compare(bar.renderedTopLeftCornerRadius, 15);
        compare(bar.renderedTopRightCornerRadius, 15);
        compare(bar.renderedBottomLeftCornerRadius, 15);
        compare(bar.renderedBottomRightCornerRadius, 15);
        compare(bar.renderedOuterTopLeftCornerRadius, 16);
        compare(bar.renderedOuterTopRightCornerRadius, 16);
        compare(bar.renderedOuterBottomLeftCornerRadius, 16);
        compare(bar.renderedOuterBottomRightCornerRadius, 16);
        compare(borderFrame.topLeftRadius, 16);
        compare(borderFrame.topRightRadius, 16);
        compare(borderFrame.bottomLeftRadius, 16);
        compare(borderFrame.bottomRightRadius, 16);
        compare(background.topLeftRadius, 15);
        compare(background.topRightRadius, 15);
        compare(background.bottomLeftRadius, 15);
        compare(background.bottomRightRadius, 15);

        bar.barHeight = 25;
        compare(bar.renderedCornerRadius, 12);
        compare(bar.renderedTopLeftCornerRadius, 12);
        compare(bar.renderedTopRightCornerRadius, 12);
        compare(bar.renderedBottomLeftCornerRadius, 12);
        compare(bar.renderedBottomRightCornerRadius, 12);
        compare(bar.renderedOuterTopLeftCornerRadius, 13);
        compare(bar.renderedOuterTopRightCornerRadius, 13);
        compare(bar.renderedOuterBottomLeftCornerRadius, 13);
        compare(bar.renderedOuterBottomRightCornerRadius, 13);
        compare(borderFrame.topLeftRadius, 13);
        compare(borderFrame.topRightRadius, 13);
        compare(borderFrame.bottomLeftRadius, 13);
        compare(borderFrame.bottomRightRadius, 13);
        compare(background.topLeftRadius, 12);
        compare(background.topRightRadius, 12);
        compare(background.bottomLeftRadius, 12);
        compare(background.bottomRightRadius, 12);

        bar.attachedToTopEdge = true;
        compare(bar.renderedTopLeftCornerRadius, 0);
        compare(bar.renderedTopRightCornerRadius, 0);
        compare(bar.renderedBottomLeftCornerRadius, 12);
        compare(bar.renderedBottomRightCornerRadius, 12);
        compare(bar.renderedOuterTopLeftCornerRadius, 0);
        compare(bar.renderedOuterTopRightCornerRadius, 0);
        compare(bar.renderedOuterBottomLeftCornerRadius, 13);
        compare(bar.renderedOuterBottomRightCornerRadius, 13);
        compare(borderFrame.topLeftRadius, 0);
        compare(borderFrame.topRightRadius, 0);
        compare(borderFrame.bottomLeftRadius, 13);
        compare(borderFrame.bottomRightRadius, 13);
        compare(background.topLeftRadius, 0);
        compare(background.topRightRadius, 0);
        compare(background.bottomLeftRadius, 12);
        compare(background.bottomRightRadius, 12);

        bar.attachedToTopEdge = false;
        compare(borderFrame.topLeftRadius, 13);
        compare(borderFrame.topRightRadius, 13);
        compare(background.topLeftRadius, 12);
        compare(background.topRightRadius, 12);
    }

    function test_barUsesSharedSemanticThemeRoles() {
        const bar = createTemporaryObject(barComponent, this);
        verify(bar !== null);

        const borderFrame = findChild(bar, "barBorderFrame");
        const background = findChild(bar, "barBackground");
        const configurationIndicator = findChild(
            bar,
            "configurationStatusIndicator"
        );
        const healthIndicator = findChild(bar, "shellHealthIndicator");
        const failureNotice = findChild(bar, "failureNotice");

        verify(borderFrame !== null);
        verify(background !== null);
        verify(configurationIndicator !== null);
        verify(healthIndicator !== null);
        verify(failureNotice !== null);

        compare(background.color, ShellTheme.floating);
        compare(borderFrame.color, ShellTheme.shellBorder);
        compare(background.border.width, 0);
        compare(configurationIndicator.color.a, 0);
        compare(healthIndicator.color, ShellTheme.errorContainer);
        compare(healthIndicator.border.color, ShellTheme.errorOutline);

        compare(failureNotice.color, ShellTheme.errorContainer);
        compare(failureNotice.border.color, ShellTheme.errorOutline);

        bar.configurationAvailable = false;
        compare(configurationIndicator.color, ShellTheme.warning);
    }

    function test_barOnlyShowsHealthIndicatorWhenDegraded() {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        verify(testWindow !== null);
        const bar = testWindow.bar;
        verify(bar !== null);
        waitForRendering(bar);

        const configurationIndicator = findChild(
            bar,
            "configurationStatusIndicator"
        );
        const indicator = findChild(bar, "shellHealthIndicator");
        const indicatorGlyph = findChild(
            bar,
            "shellHealthIndicatorGlyph"
        );
        verify(configurationIndicator !== null);
        verify(indicator !== null);
        verify(indicatorGlyph !== null);
        compare(configurationIndicator.visible, true);
        compare(indicator.visible, false);
        compare(indicatorGlyph.Accessible.ignored, true);

        bar.healthSummary = "A HyprShelld component needs attention.";
        bar.shellDegraded = true;
        compare(configurationIndicator.visible, true);
        compare(indicator.visible, true);
        compare(bar.height, 42);

        bar.shellDegraded = false;
        compare(indicator.visible, false);
        compare(bar.height, 42);
    }

    function test_barSideLabels_data() {
        return [
            { tag: "left-minimum", edge: "left", thickness: 24, frame: false },
            { tag: "right-minimum", edge: "right", thickness: 24, frame: true },
            { tag: "left-frame", edge: "left", thickness: 40, frame: true },
            { tag: "right-standalone", edge: "right", thickness: 40, frame: false },
            { tag: "top", edge: "top", thickness: 24, frame: false },
            { tag: "bottom", edge: "bottom", thickness: 40, frame: true }
        ];
    }

    function test_barSideLabels(data) {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        verify(testWindow !== null);
        const bar = createTemporaryObject(barComponent, testWindow.contentItem);
        verify(bar !== null);
        bar.edge = data.edge;
        bar.barHeight = data.thickness;
        bar.connectedFrameEnabled = data.frame;
        bar.width = bar.vertical ? data.thickness : 800;
        bar.height = bar.vertical ? 800 : data.thickness;
        bar.shellDegraded = true;
        bar.healthSummary = "A service needs attention";
        bar.startComponent = startSlotComponent;
        bar.centerComponent = centerSlotComponent;
        bar.endComponent = endSlotComponent;
        const screen = findChild(bar, "barScreenLabel");
        const indicator = findChild(bar, "shellHealthIndicator");
        const glyph = findChild(bar, "shellHealthIndicatorGlyph");
        const endSlot = findChild(bar, "barEndComponentSlot");
        const auxiliary = findChild(bar, "barAuxiliaryComponentSlot");
        const screenSlot = findChild(bar, "barScreenSlot");
        verify(screen !== null);
        verify(indicator !== null);
        verify(glyph !== null);
        verify(endSlot !== null);
        verify(auxiliary !== null);
        verify(screenSlot !== null);
        compare(indicator.Accessible.name, "HyprShelld needs attention");
        compare(indicator.Accessible.description, bar.healthSummary);
        compare(indicator.visible, true);

        for (const name of ["DP-2", "HDMI-A-1", "HDMI-A-2", "DP-1-12", "A very long monitor connector name that must fit", "屏幕 123", "", "DP-2"]) {
            bar.screenName = name;
            wait(0);
            compare(screen.Accessible.name, name);
            if (!bar.vertical || !screen.text.includes("…"))
                compare(screen.text, name);
            if (bar.vertical && screen.text.includes("…")) {
                verify(name.endsWith(screen.text.split("\n").pop()));
                compare(screen.truncated, false);
            }
            if (bar.vertical && data.thickness === 24
                    && (name === "HDMI-A-1" || name === "HDMI-A-2")) {
                verify(screen.text.includes("…"));
                verify(screen.text.endsWith(name.slice(-1)));
            }
            if (name.length === 0)
                compare(screenSlot.width, 0);
            const origin = screen.mapToItem(bar, 0, 0);
            const baseline = screen.mapToItem(bar, 1, 0);
            fuzzyCompare(baseline.x - origin.x, 1, 0.001);
            fuzzyCompare(baseline.y - origin.y, 0, 0.001);
            const glyphOrigin = glyph.mapToItem(bar, 0, 0);
            const glyphBaseline = glyph.mapToItem(bar, 1, 0);
            fuzzyCompare(glyphBaseline.x - glyphOrigin.x, 1, 0.001);
            fuzzyCompare(glyphBaseline.y - glyphOrigin.y, 0, 0.001);
            if (bar.vertical) {
                verify(screen.width <= data.thickness - 4);
                verify(screen.lineCount <= 3);
                verify(screen.height <= 60);
                verify(endSlot.width > 0);
                for (const placement of ["left", "center", "right"]) {
                    bar.auxiliaryEndComponent = startSlotComponent;
                    bar.auxiliaryPlacement = placement;
                    wait(0);
                    verify(endSlot.x + endSlot.width <= screenSlot.x);
                    verify(auxiliary.x + auxiliary.width <= screenSlot.x);
                }
            }
        }
        bar.shellDegraded = false;
        compare(indicator.visible, false);
    }

    function test_barLabelsDisplayLiteralText() {
        const window = createTemporaryObject(barWindowComponent, this);
        const bar = createTemporaryObject(barComponent, window.contentItem);
        const plain = createTemporaryQmlObject('import QtQuick; Text { textFormat: Text.PlainText }', bar);
        const screen = findChild(bar, "barScreenLabel");
        const notice = findChild(bar, "failureNoticeLabel");
        bar.screenName = "<b>DP-1</b>";
        bar.failureNoticeText = "<b>Service failed</b>";
        bar.failureNoticeVisible = true;
        for (const label of [screen, notice]) {
            plain.font = label.font;
            plain.text = label.text;
            compare(label.implicitWidth, plain.implicitWidth);
        }
        compare(findChild(bar, "failureNotice").Accessible.name, bar.failureNoticeText);
    }

    function test_barLiveEdgeTransitions() {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        const bar = createTemporaryObject(barComponent, testWindow.contentItem);
        const screen = findChild(bar, "barScreenLabel");
        const notice = findChild(bar, "failureNotice");
        const label = findChild(bar, "failureNoticeLabel");
        const background = findChild(bar, "barBackground");
        verify(screen && notice && label && background);
        bar.failureNoticeText = "A HyprShelld component needs attention.";

        for (const name of ["Virtual-1", "HDMI-A-1", "HDMI-A-2", "A very long display 12", ""]) {
            bar.screenName = name;
            for (const failed of [false, true]) {
                bar.shellDegraded = failed;
                bar.failureNoticeVisible = failed;
                for (const size of [24, 40, 64]) {
                    bar.barHeight = size;
                    for (const edge of ["top", "left", "right", "bottom", "left", "top"]) {
                        bar.edge = edge;
                        bar.width = bar.vertical ? size : 800;
                        bar.height = bar.vertical ? 800 : size;
                        wait(0);
                        compare(screen.Accessible.name, name);
                        compare(notice.Accessible.name, bar.failureNoticeText);
                        const origin = screen.mapToItem(bar, 0, 0);
                        const right = screen.mapToItem(bar, 1, 0);
                        fuzzyCompare(right.x - origin.x, 1, 0.001);
                        fuzzyCompare(right.y - origin.y, 0, 0.001);
                        if (!bar.vertical) {
                            compare(screen.text, name);
                            compare(notice.width, Math.min(background.width * 0.52,
                                label.implicitWidth + 28));
                        }
                    }
                }
            }
        }
    }

    function test_barCentersGenericSlotsWithoutFixedClock() {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        verify(testWindow !== null);
        const bar = testWindow.bar;
        verify(bar !== null);
        waitForRendering(bar);

        const startSlot = findChild(bar, "barStartComponentSlot");
        const centerSlot = findChild(bar, "barCenterComponentSlot");
        const endSlot = findChild(bar, "barEndComponentSlot");
        compare(findChild(bar, "clockLabel"), null);
        verify(startSlot !== null);
        verify(centerSlot !== null);
        verify(endSlot !== null);
        tryVerify(function() {
            return findChild(bar, "testStartComponent") !== null
                && findChild(bar, "testCenterComponent") !== null
                && findChild(bar, "testEndComponent") !== null;
        });
        const startItem = findChild(bar, "testStartComponent");
        const centerItem = findChild(bar, "testCenterComponent");
        const endItem = findChild(bar, "testEndComponent");
        compare(startSlot.active, true);
        compare(centerSlot.active, true);
        compare(endSlot.active, true);
        verify(startItem !== null);
        verify(centerItem !== null);
        verify(endItem !== null);
        compare(startSlot.height, 40);
        compare(centerSlot.height, 40);
        compare(endSlot.height, 40);
        compare(startItem.height, 40);
        compare(centerItem.height, 40);
        compare(endItem.height, 40);
        fuzzyCompare(centerSlot.x + centerSlot.width / 2,
                     (bar.width - 2 * bar.renderedBorderWidth) / 2, 0.01);
        verify(startSlot.x + startSlot.width <= centerSlot.x);
        verify(centerSlot.x + centerSlot.width <= endSlot.x);

        testWindow.width = 320;
        waitForRendering(bar);
        verify(endSlot.x >= centerSlot.x + centerSlot.width + 9);
        verify(startSlot.x + startSlot.width <= centerSlot.x);
        verify(centerSlot.x + centerSlot.width <= endSlot.x);

        bar.shellBorderWidth = 20;
        compare(bar.height, 80);
        compare(startSlot.height, 40);
        compare(centerSlot.height, 40);
        compare(endSlot.height, 40);
        compare(startItem.height, 40);
        compare(centerItem.height, 40);
        compare(endItem.height, 40);
    }

    function test_sideBrandAndFailureNotice_data() {
        return [
            {tag: "left-minimum", edge: "left", thickness: 24, frame: false},
            {tag: "right-minimum", edge: "right", thickness: 24, frame: true},
            {tag: "left-frame", edge: "left", thickness: 40, frame: true},
            {tag: "right-standalone", edge: "right", thickness: 40, frame: false},
            {tag: "left-wide", edge: "left", thickness: 64, frame: true},
            {tag: "right-wide", edge: "right", thickness: 64, frame: false},
            {tag: "left-wordmark", edge: "left", thickness: 96, frame: false}
        ];
    }

    function test_sideBrandAndFailureNotice(data) {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        const bar = createTemporaryObject(barComponent, testWindow.contentItem);
        bar.edge = data.edge;
        bar.barHeight = data.thickness;
        bar.width = data.thickness;
        bar.height = 800;
        bar.connectedFrameEnabled = data.frame;
        bar.shellDegraded = true;
        bar.startComponent = startSlotComponent;
        bar.centerComponent = centerSlotComponent;
        bar.endComponent = endSlotComponent;
        const brand = findChild(bar, "barBrandLabel");
        const brandSlot = findChild(bar, "barBrandSlot");
        const health = findChild(bar, "shellHealthIndicator");
        const screen = findChild(bar, "barScreenSlot");
        const notice = findChild(bar, "failureNotice");
        const label = findChild(bar, "failureNoticeLabel");
        const start = findChild(bar, "barStartComponentSlot");
        const center = findChild(bar, "barCenterComponentSlot");
        const end = findChild(bar, "barEndComponentSlot");
        verify(brand && brandSlot && health && screen && notice && label && start && center && end);
        const message = "A HyprShelld component needs attention.";
        bar.failureNoticeText = message;
        for (const item of [brand, label]) {
            const origin = item.mapToItem(bar, 0, 0);
            const right = item.mapToItem(bar, 1, 0);
            fuzzyCompare(right.x - origin.x, 1, 0.001);
            fuzzyCompare(right.y - origin.y, 0, 0.001);
        }
        const fits = brand.implicitWidth <= brandSlot.height - 4;
        const overview = findChild(bar, "barOverviewButton");
        verify(overview);
        compare(brandSlot.width > 0, fits);
        compare(brand.Accessible.ignored, !fits);
        compare(brand.text, "HyprShelld");
        compare(brand.lineCount, 1);
        if (!fits)
            verify(overview.Accessible.name.includes(brand.text));
        verify(!brand.truncated);
        bar.failureNoticeVisible = true;
        compare(notice.Accessible.name, message);
        compare(notice.Accessible.role, Accessible.AlertMessage);
        compare(label.text, data.thickness <= 56 ? "! Service error" : "!  " + message);
        compare(label.wrapMode, Text.Wrap);
        verify(label.width <= notice.height - 4);
        verify(label.lineCount > 1);
        verify(!label.truncated);
        verify(label.paintedHeight <= label.height);
        verify(health.x + health.width <= notice.x);
        verify(notice.x + notice.width <= screen.x);
        verify(!start.visible && !center.visible && !end.visible);
        // Reserve the full notice on an icon-only rail. When a wordmark
        // is visible, leave slightly too little room for both.
        const fullNoticeWidth = notice.width;
        const spareSpace = screen.x - (health.x + health.width) - 12 - fullNoticeWidth;
        bar.height -= Math.ceil(spareSpace) + (fits ? 2 : -2);
        verify(screen.visible);
        compare(brandSlot.width, 0);
        compare(notice.width, fullNoticeWidth);
        verify(!label.truncated);

        bar.height = 128;
        tryVerify(() => !screen.visible);
        verify(notice.width > 0);
        compare(label.text, "! Error");
        compare(label.truncated, false);
        verify(label.paintedHeight <= label.height);
        if (brandSlot.width === 0)
            verify(brand.Accessible.ignored);
        verify(health.x + health.width <= notice.x);
        verify(notice.x + notice.width <= bar.height);
        compare(notice.Accessible.name, message);
        bar.failureNoticeVisible = false;
        verify(screen.visible);
        verify(start.visible && center.visible && end.visible);
        bar.height = 800;
        compare(brandSlot.width > 0, fits);
        compare(brand.Accessible.ignored, !fits);
    }

    function test_horizontalBrandAndFailureNotice_data() {
        return [{tag: "top", edge: "top"}, {tag: "bottom", edge: "bottom"}];
    }

    function test_horizontalBrandAndFailureNotice(data) {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        const bar = createTemporaryObject(barComponent, testWindow.contentItem);
        bar.edge = data.edge;
        bar.width = 800;
        bar.height = 40;
        bar.failureNoticeText = "A HyprShelld component needs attention.";
        bar.failureNoticeVisible = true;
        const brand = findChild(bar, "barBrandLabel");
        const notice = findChild(bar, "failureNotice");
        const label = findChild(bar, "failureNoticeLabel");
        const background = findChild(bar, "barBackground");
        verify(brand && notice && label && background);
        for (const item of [brand, label]) {
            const origin = item.mapToItem(bar, 0, 0);
            const right = item.mapToItem(bar, 1, 0);
            fuzzyCompare(right.x - origin.x, 1, 0.001);
            fuzzyCompare(right.y - origin.y, 0, 0.001);
        }
        compare(brand.text, "HyprShelld");
        compare(brand.font.pixelSize, 16);
        compare(label.text, "!  " + bar.failureNoticeText);
        compare(label.wrapMode, Text.NoWrap);
        compare(notice.width, Math.min(background.width * 0.52, label.implicitWidth + 28));
        compare(notice.x, (background.width - notice.width) / 2);
    }

    function test_failureNoticeTemporarilyHidesWidgetRegions() {
        const testWindow = createTemporaryObject(barWindowComponent, this);
        verify(testWindow !== null);
        const bar = testWindow.bar;
        verify(bar !== null);
        waitForRendering(bar);

        const centerSlot = findChild(bar, "barCenterComponentSlot");
        const notice = findChild(bar, "failureNotice");
        const noticeLabel = findChild(bar, "failureNoticeLabel");
        verify(centerSlot !== null);
        verify(notice !== null);
        verify(noticeLabel !== null);
        compare(noticeLabel.Accessible.ignored, true);
        compare(centerSlot.visible, true);
        compare(notice.visible, false);

        bar.failureNoticeText = "A HyprShelld component needs attention.";
        bar.failureNoticeVisible = true;
        compare(centerSlot.visible, false);
        compare(notice.visible, true);
        verify(noticeLabel.text.includes(bar.failureNoticeText));
        compare(bar.height, 42);

        bar.failureNoticeVisible = false;
        compare(centerSlot.visible, true);
        compare(notice.visible, false);
        compare(bar.height, 42);
    }
}
