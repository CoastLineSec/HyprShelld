pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "LauncherPanel"
    when: windowShown

    readonly property var categoryFixture: [
        {
            categoryId: "all",
            name: "All",
            iconSource: ""
        },
        {
            categoryId: "favorites",
            name: "Favorites",
            iconSource: ""
        },
        {
            categoryId: "development",
            name: "Development",
            iconSource: ""
        },
        {
            categoryId: "internet",
            name: "Internet",
            iconSource: ""
        },
        {
            categoryId: "office",
            name: "Office",
            iconSource: ""
        },
        {
            categoryId: "graphics",
            name: "Graphics",
            iconSource: ""
        },
        {
            categoryId: "audio-video",
            name: "Audio & Video",
            iconSource: ""
        },
        {
            categoryId: "games",
            name: "Games",
            iconSource: ""
        },
        {
            categoryId: "system",
            name: "System",
            iconSource: ""
        },
        {
            categoryId: "utilities",
            name: "Utilities",
            iconSource: ""
        },
        {
            categoryId: "other",
            name: "Other",
            iconSource: ""
        }
    ]

    readonly property var applicationFixture: [
        {
            desktopId: "org.example.Terminal.desktop",
            name: "Terminal",
            genericName: "Terminal Emulator",
            comment: "Run commands",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.example.Editor.desktop",
            name: "Text Editor",
            genericName: "Source editor",
            comment: "Edit plain-text files",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.example.Browser.desktop",
            name: "Web Browser",
            genericName: "Browser",
            comment: "Browse the web",
            iconSource: "",
            hasActions: true
        },
        {
            desktopId: "org.example.Files.desktop",
            name: "Files",
            genericName: "File Manager",
            comment: "Browse files and folders",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.example.Mail.desktop",
            name: "Mail",
            genericName: "Email Client",
            comment: "Read and write email",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.example.Music.desktop",
            name: "Music",
            genericName: "Audio Player",
            comment: "Play the music library",
            iconSource: "",
            hasActions: false
        },
        {
            desktopId: "org.example.Markup.desktop",
            name: "<b>Literal & safe</b>",
            genericName: "<i>Not rich text</i>",
            comment: "<script>not markup</script>",
            iconSource: "",
            hasActions: true
        }
    ]

    readonly property var actionFixture: [
        {
            actionId: "new-window",
            name: "New Window",
            iconSource: ""
        },
        {
            actionId: "private-window",
            name: "New Private Window",
            iconSource: ""
        }
    ]

    Component {
        id: launcherWindowComponent

        Window {
            id: hostWindow

            property alias panel: launcherPanel
            property bool echoAuthorityRequests: true
            property int panelMargin: 16
            property bool shellBorderEnabled: true
            property int shellBorderWidth: 1

            width: 1040
            height: 760
            visible: true
            color: ShellTheme.canvas

            LauncherPanel {
                id: launcherPanel

                anchors.fill: parent
                anchors.margins: hostWindow.panelMargin
                categoryModel: testCase.categoryFixture
                applicationModel: testCase.applicationFixture
                actionModel: testCase.actionFixture
                shellBorderEnabled: hostWindow.shellBorderEnabled
                shellBorderWidth: hostWindow.shellBorderWidth
                selectedCategoryId: "all"
                selectedDesktopId: "org.example.Terminal.desktop"
                selectedApplicationIndex: 0
                catalogStatus: "ready"
                animationsEnabled: false
            }

            Connections {
                target: launcherPanel

                function onCategoryRequested(categoryId) {
                    if (hostWindow.echoAuthorityRequests)
                        launcherPanel.selectedCategoryId = categoryId;
                }

                function onFilterRequested(filterText) {
                    if (hostWindow.echoAuthorityRequests)
                        launcherPanel.filterText = filterText;
                }

                function onSelectionRequested(desktopId) {
                    if (!hostWindow.echoAuthorityRequests || !launcherPanel.catalogUsable
                            || launcherPanel.queryPending || launcherPanel.queryErrorText.length)
                        return;
                    launcherPanel.selectedDesktopId = desktopId;
                    const rows = launcherPanel.applicationModel;
                    for (let index = 0; index < rows.length; ++index) {
                        if (String(rows[index].desktopId) === desktopId) {
                            launcherPanel.selectedApplicationIndex = index;
                            return;
                        }
                    }
                    launcherPanel.selectedApplicationIndex = -1;
                }
            }
        }
    }

    SignalSpy {
        id: filterSpy
        signalName: "filterRequested"
    }

    SignalSpy {
        id: categorySpy
        signalName: "categoryRequested"
    }

    SignalSpy {
        id: selectionSpy
        signalName: "selectionRequested"
    }

    SignalSpy {
        id: actionsSpy
        signalName: "actionsRequested"
    }

    SignalSpy {
        id: activateSpy
        signalName: "activateRequested"
    }

    SignalSpy {
        id: retrySpy
        signalName: "retryRequested"
    }

    SignalSpy {
        id: dismissSpy
        signalName: "dismissRequested"
    }

    function makeWindow(width, height, panelMargin) {
        const window = createTemporaryObject(
            launcherWindowComponent,
            testCase,
            {
                width: width || 1040,
                height: height || 760,
                panelMargin: panelMargin === undefined ? 16 : panelMargin
            }
        );
        verify(window !== null);
        waitForRendering(window.panel);
        wait(0);
        attachSpies(window.panel);
        return window;
    }

    function makeBodySizedWindow(
        bodyWidth,
        bodyHeight,
        shellBorderEnabled,
        shellBorderWidth
    ) {
        const renderedBorderWidth = shellBorderEnabled
            ? Math.max(0, Math.min(20, shellBorderWidth)) : 0;
        const panelMargin = 16;
        const window = createTemporaryObject(
            launcherWindowComponent,
            testCase,
            {
                width: bodyWidth + renderedBorderWidth * 2
                    + panelMargin * 2,
                height: bodyHeight + renderedBorderWidth * 2
                    + panelMargin * 2,
                panelMargin: panelMargin,
                shellBorderEnabled: shellBorderEnabled,
                shellBorderWidth: shellBorderWidth
            }
        );
        verify(window !== null);
        waitForRendering(window.panel);
        wait(0);
        attachSpies(window.panel);
        return window;
    }

    function attachSpies(panel) {
        const spies = [
            filterSpy,
            categorySpy,
            selectionSpy,
            actionsSpy,
            activateSpy,
            retrySpy,
            dismissSpy
        ];
        for (const spy of spies) {
            spy.target = panel;
            spy.clear();
        }
    }

    function detachSpies() {
        const spies = [
            filterSpy,
            categorySpy,
            selectionSpy,
            actionsSpy,
            activateSpy,
            retrySpy,
            dismissSpy
        ];
        for (const spy of spies) {
            spy.target = null;
            spy.clear();
        }
    }

    function lastArgument(spy, argumentIndex) {
        verify(spy.count > 0);
        return spy.signalArguments[spy.count - 1][argumentIndex || 0];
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

    function visibleCopy(node) {
        return textItems(node)
            .filter(item => item.visible && String(item.text).length > 0)
            .map(item => String(item.text))
            .join("\n");
    }

    function verifyWithin(item, ancestor) {
        verify(item !== null);
        const origin = item.mapToItem(ancestor, 0, 0);
        verify(origin.x >= -0.5, item.objectName + " left overflow");
        verify(origin.y >= -0.5, item.objectName + " top overflow");
        verify(
            origin.x + item.width <= ancestor.width + 0.5,
            item.objectName + " right overflow"
        );
        verify(
            origin.y + item.height <= ancestor.height + 0.5,
            item.objectName + " bottom overflow"
        );
    }

    function setSelection(panel, index) {
        panel.selectedApplicationIndex = index;
        panel.selectedDesktopId = index >= 0
            ? String(panel.applicationModel[index].desktopId) : "";
        wait(0);
    }

    function cleanup() {
        detachSpies();
        ShellTheme.previewMode = "";
    }

    function test_sharedBorderExpandsOutsidePreferredBody_data() {
        return [
            { tag: "zero", enabled: true, width: 0, rendered: 0 },
            { tag: "one", enabled: true, width: 1, rendered: 1 },
            { tag: "five", enabled: true, width: 5, rendered: 5 },
            { tag: "twenty", enabled: true, width: 20, rendered: 20 },
            {
                tag: "disabled-retains-width",
                enabled: false,
                width: 20,
                rendered: 0
            }
        ];
    }

    function test_sharedBorderExpandsOutsidePreferredBody(data) {
        const window = makeBodySizedWindow(
            780,
            640,
            data.enabled,
            data.width
        );
        const panel = window.panel;
        const frame = findChild(panel, "launcherBorderFrame");
        const body = findChild(panel, "launcherBody");
        const content = findChild(panel, "launcherContent");

        verify(frame !== null);
        verify(body !== null);
        verify(content !== null);
        compare(panel.preferredBodyWidth, 780);
        compare(panel.preferredBodyHeight, 640);
        compare(panel.renderedBorderWidth, data.rendered);
        compare(panel.implicitWidth, 780 + data.rendered * 2);
        compare(panel.implicitHeight, 640 + data.rendered * 2);
        compare(panel.width, panel.implicitWidth);
        compare(panel.height, panel.implicitHeight);
        compare(panel.renderedBodyWidth, 780);
        compare(panel.renderedBodyHeight, 640);
        compare(body.x, data.rendered);
        compare(body.y, data.rendered);
        compare(body.width, 780);
        compare(body.height, 640);
        compare(content.x, 20);
        compare(content.y, 20);
        compare(content.width, 740);
        compare(content.height, 600);
        compare(panel.compact, false);
        compare(panel.shortLayout, false);
        compare(panel.renderedBodyCornerRadius, 24);
        compare(panel.renderedOuterCornerRadius, 24 + data.rendered);
        compare(frame.visible, data.rendered > 0);
        compare(frame.color, ShellTheme.shellBorder);

        ShellTheme.previewMode = "light";
        wait(0);
        compare(frame.color, ShellTheme.shellBorder);
    }

    function test_constrainedGeometryUsesBodyForResponsiveLayout() {
        const compactWindow = makeBodySizedWindow(620, 500, true, 20);
        const compactPanel = compactWindow.panel;
        const compactBody = findChild(compactPanel, "launcherBody");
        const compactContent = findChild(compactPanel, "launcherContent");

        compare(compactPanel.width, 660);
        compare(compactPanel.height, 540);
        compare(compactPanel.renderedBodyWidth, 620);
        compare(compactPanel.renderedBodyHeight, 500);
        compare(compactPanel.compact, true);
        compare(compactPanel.shortLayout, true);
        compare(compactPanel.renderedBodyCornerRadius, 18);
        compare(compactPanel.renderedOuterCornerRadius, 38);
        compare(compactBody.x, 20);
        compare(compactBody.y, 20);
        compare(compactContent.x, 12);
        compare(compactContent.y, 12);

        const thresholdWindow = makeBodySizedWindow(640, 520, true, 20);
        const thresholdPanel = thresholdWindow.panel;
        const thresholdContent = findChild(
            thresholdPanel,
            "launcherContent"
        );

        compare(thresholdPanel.width, 680);
        compare(thresholdPanel.height, 560);
        compare(thresholdPanel.renderedBodyWidth, 640);
        compare(thresholdPanel.renderedBodyHeight, 520);
        compare(thresholdPanel.compact, false);
        compare(thresholdPanel.shortLayout, false);
        compare(thresholdContent.x, 20);
        compare(thresholdContent.y, 20);
    }

    function test_readyBrowseUsesFixedCategoriesAndSafeDisplayRoles() {
        const window = makeWindow();
        const panel = window.panel;
        const picker = findChild(panel, "launcherCategoryPicker");
        const filter = findChild(panel, "launcherFilterInput");
        const grid = findChild(panel, "launcherApplicationGrid");
        const tile = findChild(
            panel,
            "launcherApplication-org.example.Terminal.desktop"
        );
        const markupTile = findChild(
            panel,
            "launcherApplication-org.example.Markup.desktop"
        );

        verify(picker !== null);
        verify(filter !== null);
        verify(grid !== null);
        verify(tile !== null);
        verify(markupTile !== null);
        compare(panel.objectName, "launcherPanel");
        compare(picker.categoryModel.length, 11);
        compare(
            picker.categoryModel.map(category => category.categoryId),
            [
                "all",
                "favorites",
                "development",
                "internet",
                "office",
                "graphics",
                "audio-video",
                "games",
                "system",
                "utilities",
                "other"
            ]
        );
        compare(panel.selectedCategoryId, "all");
        compare(panel.selectedDesktopId, "org.example.Terminal.desktop");
        compare(tile.Accessible.role, Accessible.Button);
        compare(tile.Accessible.name, "Terminal");
        verify(tile.Accessible.description.indexOf("Run commands") >= 0
            || tile.Accessible.description.indexOf("Terminal Emulator") >= 0);
        verify(tile.width >= 44);
        verify(tile.height >= 44);
        compare(markupTile.Accessible.name, "<b>Literal & safe</b>");
        const markupName = exactTextItem(markupTile, "<b>Literal & safe</b>");
        const markupGeneric = exactTextItem(
            markupTile,
            "<i>Not rich text</i>"
        );
        verify(markupName !== null);
        verify(markupGeneric !== null);
        compare(markupName.textFormat, Text.PlainText);
        compare(markupGeneric.textFormat, Text.PlainText);
        compare(filter.Accessible.role, Accessible.EditableText);
        verify(filter.Accessible.name.length > 0);
        verify(filter.height >= 44);
        compare(findChild(panel, "launcherStatusPane").visible, false);
        compare(findChild(panel, "launcherEmptyState").visible, false);
        compare(findChild(panel, "launcherStatusBanner").visible, false);
        compare(findChild(panel, "launcherQueryProgress").visible, false);
        compare(findChild(panel, "launcherQueryAlert").visible, false);
        compare(findChild(panel, "launcherActionProgress").visible, false);
        compare(findChild(panel, "launcherActivationAlert").visible, false);
    }

    function test_queryFailureRetainsTheGridAndReportsSafeCopy() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const alert = findChild(panel, "launcherQueryAlert");
        const selectedDesktopId = panel.selectedDesktopId;

        panel.queryErrorText = "Filtering is temporarily unavailable.";
        wait(0);
        compare(alert.visible, true);
        compare(grid.visible, true);
        compare(panel.selectedDesktopId, selectedDesktopId);
        compare(grid.interactive, false);
        activateSpy.clear();
        panel.focusFilter();
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 0);
        verify(visibleCopy(alert).indexOf(panel.queryErrorText) >= 0);
        compare(alert.Accessible.role, Accessible.AlertMessage);
        verify(alert.Accessible.name.length > 0);

        panel.queryErrorText = "";
        wait(0);
        compare(alert.visible, false);
    }

    function test_filterFeedbackWaitsForLastChange() {
        const window = makeWindow();
        const panel = window.panel;
        const progress = findChild(panel, "launcherQueryProgress");
        wait(20); // Let the opening frame settle before timing input.
        panel.queryPending = true;
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 0);
        wait(80);
        compare(progress.visible, false);
        panel.queryPending = false;
        wait(180);
        compare(progress.visible, false);

        panel.queryPending = true;
        for (const text of ["e", "ed", "edi", "edit"]) {
            wait(50);
            compare(progress.visible, false);
            panel.filterText = text;
        }
        wait(80);
        panel.selectedCategoryId = "development";
        wait(80);
        compare(progress.visible, false);
        tryCompare(progress, "visible", true, 500);
        panel.filterText = "editor";
        compare(progress.visible, false);
        panel.queryPending = false;
        compare(progress.visible, false);

        panel.queryPending = true;
        tryCompare(progress, "visible", true, 500);
        panel.queryPending = false;
        compare(progress.visible, false);
        compare(activateSpy.count, 0);
    }

    function test_filterPreservesOnlyAnExistingNoMatch() {
        const window = makeWindow();
        const panel = window.panel;
        const empty = findChild(panel, "launcherEmptyState");
        const progress = findChild(panel, "launcherQueryProgress");
        panel.applicationModel = [];
        panel.filterText = "no matches";
        wait(0);
        compare(empty.visible, true);

        panel.filterText = "no matches either";
        panel.queryPending = true;
        wait(80);
        compare(empty.visible, true);
        compare(progress.visible, false);
        panel.selectedCategoryId = "development";
        compare(empty.visible, false);
        tryCompare(progress, "visible", true, 500);
        compare(empty.visible, false);
        panel.queryPending = false;
        wait(0);
        compare(empty.visible, true);

        panel.filterText = "";
        panel.queryPending = true;
        compare(empty.visible, false);
        panel.queryPending = false;
        wait(0);
        compare(empty.visible, true);
        panel.filterText = "new";
        panel.queryPending = true;
        compare(empty.visible, false);
        panel.queryPending = false;
        wait(0);
        panel.queryPending = true;
        panel.filterText = "newer";
        compare(empty.visible, true);
        tryCompare(progress, "visible", true, 500);
        compare(empty.visible, false);
    }

    function test_closingStopsFilterFeedback() {
        const window = makeWindow();
        const panel = window.panel;
        const progress = findChild(panel, "launcherQueryProgress");
        panel.queryPending = true;
        window.hide();
        wait(200);
        window.show();
        compare(progress.visible, false);
        tryCompare(progress, "visible", true, 500);
        panel.selectedSourceId = "settings";
        compare(progress.visible, false);
        panel.selectedSourceId = "applications";
        compare(progress.visible, false);
        tryCompare(progress, "visible", true, 500);
    }

    function test_filterShortcutQueryProgressAndEscapeDismissal() {
        const window = makeWindow();
        const panel = window.panel;
        const filter = findChild(panel, "launcherFilterInput");
        const grid = findChild(panel, "launcherApplicationGrid");
        const queryProgress = findChild(panel, "launcherQueryProgress");

        panel.focusApplications();
        keyClick(Qt.Key_F, Qt.ControlModifier);
        tryCompare(filter, "activeFocus", true);
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_D);
        keyClick(Qt.Key_I);
        keyClick(Qt.Key_T);
        keyClick(Qt.Key_O);
        keyClick(Qt.Key_R);
        tryVerify(() => filterSpy.count > 0);
        compare(lastArgument(filterSpy), "editor");
        tryCompare(panel, "filterText", "editor");

        panel.queryPending = true;
        tryCompare(queryProgress, "visible", true);
        compare(grid.visible, true);
        compare(panel.selectedDesktopId, "org.example.Terminal.desktop");
        panel.queryPending = false;
        compare(queryProgress.visible, false);

        dismissSpy.clear();
        filter.forceActiveFocus();
        keyClick(Qt.Key_Escape);
        compare(dismissSpy.count, 1);
    }

    function test_catalogStatusAndRetryStates() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const statusPane = findChild(panel, "launcherStatusPane");
        const statusBanner = findChild(panel, "launcherStatusBanner");

        panel.catalogStatus = "initializing";
        wait(0);
        compare(statusPane.visible, true);
        compare(statusBanner.visible, false);
        compare(grid.visible, false);
        verify(visibleCopy(statusPane).length > 0);

        panel.catalogStatus = "unavailable";
        panel.catalogErrorCode = "source-unavailable";
        wait(0);
        compare(statusPane.visible, true);
        compare(statusBanner.visible, false);
        compare(grid.visible, false);
        let retry = findChild(panel, "launcherRetryButton");
        verify(retry !== null);
        compare(retry.visible, true);
        verify(retry.height >= 44);
        retrySpy.clear();
        mouseClick(retry);
        compare(retrySpy.count, 1);

        panel.catalogStatus = "degraded";
        panel.catalogErrorCode = "monitor-unavailable";
        wait(0);
        compare(statusPane.visible, false);
        compare(statusBanner.visible, true);
        compare(grid.visible, true);
        retry = findChild(panel, "launcherRetryButton");
        verify(retry !== null);
        compare(retry.visible, true);
        verify(statusBanner.Accessible.name.length > 0
            || statusBanner.Accessible.description.length > 0);
    }

    function test_generationExhaustedIsNonRetryable() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const statusPane = findChild(panel, "launcherStatusPane");
        const statusBanner = findChild(panel, "launcherStatusBanner");
        const retry = findChild(panel, "launcherRetryButton");
        const expectedCopy =
            "The application catalog can no longer be updated safely.";

        panel.catalogStatus = "degraded";
        panel.catalogErrorCode = "generation-exhausted";
        wait(0);
        compare(grid.visible, true);
        compare(statusBanner.visible, true);
        verify(visibleCopy(statusBanner).indexOf(expectedCopy) >= 0);
        compare(retry.visible, false);
        compare(retry.enabled, false);

        panel.catalogStatus = "unavailable";
        wait(0);
        compare(grid.visible, false);
        compare(statusBanner.visible, false);
        compare(statusPane.visible, true);
        verify(visibleCopy(statusPane).indexOf(expectedCopy) >= 0);
        compare(retry.visible, false);
        compare(retry.enabled, false);
        compare(retrySpy.count, 0);
    }

    function test_readyEmptyCopyDistinguishesBrowseFilterAndCategory() {
        const window = makeWindow();
        const panel = window.panel;
        const empty = findChild(panel, "launcherEmptyState");

        panel.applicationModel = [];
        panel.selectedDesktopId = "";
        panel.selectedApplicationIndex = -1;
        panel.selectedCategoryId = "all";
        panel.filterText = "";
        wait(0);
        compare(empty.visible, true);
        const allCopy = visibleCopy(empty);
        verify(allCopy.length > 0);

        panel.filterText = "nothing-matches";
        wait(0);
        const filterCopy = visibleCopy(empty);
        verify(filterCopy.length > 0);
        verify(filterCopy !== allCopy);
        verify(filterCopy.toLowerCase().indexOf("nothing-matches") >= 0
            || filterCopy.toLowerCase().indexOf("match") >= 0);

        panel.filterText = "";
        panel.selectedCategoryId = "favorites";
        wait(0);
        const favoritesCopy = visibleCopy(empty);
        verify(favoritesCopy.length > 0);
        verify(favoritesCopy !== allCopy);
        verify(favoritesCopy !== filterCopy);

        panel.selectedCategoryId = "utilities";
        wait(0);
        const categoryCopy = visibleCopy(empty);
        verify(categoryCopy.length > 0);
        verify(categoryCopy !== allCopy);
        verify(categoryCopy !== favoritesCopy);
    }

    function test_ltrKeyboardNavigationAndActivation() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const filter = findChild(panel, "launcherFilterInput");

        panel.layoutDirection = Qt.LeftToRight;
        setSelection(panel, 1);
        panel.focusApplications();
        tryCompare(grid, "keyboardNavigationActive", true);

        selectionSpy.clear();
        keyClick(Qt.Key_Right);
        tryCompare(panel, "selectedApplicationIndex", 2);
        compare(lastArgument(selectionSpy), "org.example.Browser.desktop");

        keyClick(Qt.Key_Home);
        tryCompare(panel, "selectedApplicationIndex", 0);
        compare(lastArgument(selectionSpy), "org.example.Terminal.desktop");
        keyClick(Qt.Key_End);
        tryCompare(
            panel,
            "selectedApplicationIndex",
            applicationFixture.length - 1
        );
        compare(lastArgument(selectionSpy), "org.example.Markup.desktop");

        setSelection(panel, 1);
        activateSpy.clear();
        panel.focusApplications();
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0), "org.example.Editor.desktop");
        compare(lastArgument(activateSpy, 1), "");

        filter.forceActiveFocus();
        tryCompare(filter, "activeFocus", true);
        setSelection(panel, 0);
        selectionSpy.clear();
        keyClick(Qt.Key_Down);
        tryCompare(grid, "keyboardNavigationActive", true);
        verify(panel.selectedApplicationIndex >= 0);
        verify(selectionSpy.count <= 1);
    }

    function test_tabTraversalAndPointerThenArrowNavigation() {
        const window = makeWindow();
        const panel = window.panel;
        const filter = findChild(panel, "launcherFilterInput");
        const picker = findChild(panel, "launcherCategoryPicker");
        const grid = findChild(panel, "launcherApplicationGrid");
        const browser = findChild(
            panel,
            "launcherApplication-org.example.Browser.desktop"
        );

        tryCompare(filter, "activeFocus", true);
        keyClick(Qt.Key_Tab);
        tryCompare(picker, "activeFocus", true);
        keyClick(Qt.Key_Tab);
        tryCompare(grid, "activeFocus", true);
        compare(grid.keyboardNavigationActive, true);
        keyClick(Qt.Key_Backtab);
        tryCompare(picker, "activeFocus", true);

        panel.focusApplications();
        tryCompare(grid, "activeFocus", true);
        mouseMove(filter, 20, 20);
        mouseMove(browser, browser.width / 2, browser.height / 2);
        tryCompare(panel, "selectedApplicationIndex", 2);
        compare(panel.selectedDesktopId, "org.example.Browser.desktop");
        compare(grid.keyboardNavigationActive, false);

        selectionSpy.clear();
        keyClick(Qt.Key_Right);
        tryCompare(panel, "selectedApplicationIndex", 3);
        compare(lastArgument(selectionSpy), "org.example.Files.desktop");
        compare(grid.keyboardNavigationActive, true);
    }

    function test_stationaryHoverPreservesKeyboardSelection() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const browser = findChild(
            panel,
            "launcherApplication-org.example.Browser.desktop"
        );
        const pointerX = browser.width / 2;
        const pointerY = browser.height / 2;

        panel.focusApplications();
        mouseMove(findChild(panel, "launcherFilterInput"), 20, 20);
        mouseMove(browser, pointerX, pointerY);
        tryCompare(panel, "selectedApplicationIndex", 2);
        keyClick(Qt.Key_Right);
        tryCompare(panel, "selectedApplicationIndex", 3);

        selectionSpy.clear();
        mouseMove(browser, pointerX, pointerY);
        compare(panel.selectedApplicationIndex, 3);
        compare(grid.keyboardNavigationActive, true);
        compare(selectionSpy.count, 0);

        // A real move within the still-hovered tile returns to pointer input.
        mouseMove(browser, pointerX + 1, pointerY);
        tryCompare(panel, "selectedApplicationIndex", 2);
        compare(grid.keyboardNavigationActive, false);
        compare(lastArgument(selectionSpy), "org.example.Browser.desktop");
    }

    function appView(grid) {
        return grid.children.find(child => child instanceof GridView);
    }

    function manyApps() {
        return Array.from({length: 80}, (_, index) => Object.assign({}, applicationFixture[0], {
            desktopId: "org.example.Item" + index + ".desktop",
            name: "Example " + index
        }));
    }

    function test_pointerAcrossRebuiltTiles_data() {
        return [{tag: "resting"}, {tag: "moved-during-wait"}];
    }

    function test_pointerAcrossRebuiltTiles(data) {
        const panel = makeWindow().panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const view = appView(grid);
        const filter = findChild(panel, "launcherFilterInput");
        mouseMove(filter, 20, 20);
        const x = Math.round(view.cellWidth * 2.5);
        mouseMove(view, x, 48);
        tryCompare(panel, "selectedApplicationIndex", 2);
        wait(30);
        panel.queryPending = true;
        panel.filterText = "a";
        const shift = data.tag === "resting" ? 0 : 7;
        if (shift)
            mouseMove(view, x + shift, 48);
        panel.applicationModel = applicationFixture.slice(0, 5);
        setSelection(panel, 0);
        panel.queryPending = false;
        wait(100);
        compare(panel.selectedApplicationIndex, 0);
        compare(view.currentIndex, 0);
        panel.focusFilter();
        keyClick(Qt.Key_Return);
        compare(lastArgument(activateSpy, 0), applicationFixture[0].desktopId);
        mouseMove(view, x + shift + 1, 48);
        tryCompare(panel, "selectedApplicationIndex", 2);
        mouseMove(filter, 20, 20);
    }

    function test_gridScrollDistinguishesWheelFromArrows() {
        const panel = makeWindow().panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const view = appView(grid);
        const filter = findChild(panel, "launcherFilterInput");
        const x = Math.round(view.cellWidth / 2);
        mouseMove(filter, 20, 20);
        mouseMove(view, x, 56);
        setSelection(panel, 2);
        mouseWheel(view, x, 56, 0, -120);
        wait(60);
        compare(panel.selectedApplicationIndex, 2);
        panel.applicationModel = manyApps();
        setSelection(panel, 0);
        panel.focusApplications();
        for (let i = 1; i <= 6; ++i) {
            keyClick(Qt.Key_Down);
            wait(60);
            compare(panel.selectedApplicationIndex, i * grid.columnCount);
        }
        verify(view.contentY > view.originY);
        const previous = view.contentY;
        mouseWheel(view, x, 56, 0, -240);
        tryVerify(() => view.contentY > previous);
        tryCompare(view, "moving", false);
        const hovered = view.indexAt(x, view.contentY + 56);
        verify(hovered > 0);
        tryCompare(panel, "selectedApplicationIndex", hovered);

        mouseWheel(view, x, 56, 0, -240);
        panel.queryPending = true;
        panel.filterText = "Example";
        panel.applicationModel = manyApps();
        setSelection(panel, 0);
        panel.queryPending = false;
        wait(300);
        compare(panel.selectedApplicationIndex, 0);
        compare(view.currentIndex, 0);
        compare(view.contentY, view.originY);
        mouseMove(filter, 20, 20);
    }

    function test_firstPointerPositionIsOnlyABaseline_data() {
        return [{tag: "window"}, {tag: "panel"}];
    }

    function test_firstPointerPositionIsOnlyABaseline(data) {
        const window = makeWindow();
        const panel = window.panel;
        const view = appView(findChild(panel, "launcherApplicationGrid"));
        const filter = findChild(panel, "launcherFilterInput");
        const x = Math.round(view.cellWidth * 2.5);
        mouseMove(filter, 20, 20);
        setSelection(panel, 1);
        const host = data.tag === "window" ? window : panel;
        host.visible = false;
        wait(0);
        host.visible = true;
        // First position on the newly shown surface. No preceding move.
        mouseMove(view, x, 48, 0);
        wait(60);
        compare(panel.selectedApplicationIndex, 1);
        mouseClick(view, x, 48);
        compare(panel.selectedApplicationIndex, 2);
        compare(lastArgument(activateSpy, 0), applicationFixture[2].desktopId);
        mouseMove(filter, 20, 20);
    }

    function test_blockedGridKeepsSelection_data() {
        return [{tag: "same"}, {tag: "shorter"}, {tag: "error"}];
    }

    function test_blockedGridKeepsSelection(data) {
        const panel = makeWindow().panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const view = appView(grid);
        const filter = findChild(panel, "launcherFilterInput");
        mouseMove(filter, 20, 20);
        if (data.tag === "error")
            panel.queryErrorText = "Unavailable";
        else
            panel.queryPending = true;
        wait(0);
        const tile = view.itemAtIndex(2);
        mouseMove(tile, 30, 40);
        mouseClick(tile, 30, 40);
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 0);
        compare(panel.selectedApplicationIndex, 0);
        compare(view.currentIndex, 0);
        if (data.tag === "shorter")
            panel.applicationModel = applicationFixture.slice(0, 2);
        panel.queryPending = false;
        panel.queryErrorText = "";
        wait(0);
        compare(activateSpy.count, 0);
        panel.focusFilter();
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0), applicationFixture[0].desktopId);
        mouseMove(filter, 20, 20);
    }

    function test_lateArrowDuringReloadIsDropped() {
        const panel = makeWindow().panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const view = appView(grid);
        panel.focusApplications();
        tryCompare(grid, "activeFocus", true);
        // keyClick pumps the event loop between press and release. Call
        // the Down handler directly so the reload precedes publication.
        grid.moveVertical(1);
        compare(view.currentIndex, grid.columnCount);
        compare(panel.selectedApplicationIndex, 0);
        panel.queryPending = true;
        wait(0);
        panel.queryPending = false;
        compare(panel.selectedApplicationIndex, 0);
        panel.focusFilter();
        keyClick(Qt.Key_Return);
        compare(lastArgument(activateSpy, 0), applicationFixture[0].desktopId);
        compare(view.currentIndex, 0);
    }

    function test_fastArrowActivation_data() {
        return [{tag: "enter", key: Qt.Key_Return}, {tag: "space", key: Qt.Key_Space},
                {tag: "menu", key: Qt.Key_Menu}];
    }

    function test_fastArrowActivation(data) {
        const panel = makeWindow().panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        panel.focusApplications();
        tryCompare(grid, "activeFocus", true);
        grid.moveVertical(1);
        keyClick(data.key, Qt.NoModifier, 0);
        const spy = data.key === Qt.Key_Menu ? actionsSpy : activateSpy;
        compare(spy.count, 1);
        compare(lastArgument(spy, 0), applicationFixture[grid.columnCount].desktopId);
        compare(panel.selectedApplicationIndex, grid.columnCount);
    }

    function test_enterDuringEditIsIgnoredAndNeverReplayed() {
        const window = makeWindow();
        const panel = window.panel;
        setSelection(panel, 0);
        panel.focusFilter();
        panel.filterRequested.connect(() => { panel.queryPending = true; });
        activateSpy.clear();
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_Return);
        compare(panel.queryPending, true);
        compare(activateSpy.count, 0);
        setSelection(panel, 1);
        panel.queryPending = false;
        wait(0);
        compare(activateSpy.count, 0);
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0), "org.example.Editor.desktop");
    }

    function test_queryPendingSuppressesGridActivation() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const drawer = findChild(panel, "launcherActionDrawer");

        setSelection(panel, 0);
        panel.focusApplications();
        tryCompare(grid, "activeFocus", true);
        panel.queryPending = true;
        wait(0);
        compare(grid.interactive, false);
        compare(grid.enabled, false);

        activateSpy.clear();
        actionsSpy.clear();
        keyClick(Qt.Key_Return);
        keyClick(Qt.Key_Space);
        keyClick(Qt.Key_Menu);
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        compare(activateSpy.count, 0);
        compare(actionsSpy.count, 0);
        compare(drawer.expanded, false);

        panel.queryPending = false;
        panel.focusApplications();
        tryCompare(grid, "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0),
                "org.example.Terminal.desktop");
    }

    function test_rtlKeyboardNavigationUsesVisualDirection() {
        const window = makeWindow();
        const panel = window.panel;
        const picker = findChild(panel, "launcherCategoryPicker");
        const grid = findChild(panel, "launcherApplicationGrid");

        panel.layoutDirection = Qt.RightToLeft;
        wait(0);
        let pickerOrigin = picker.mapToItem(panel, 0, 0);
        let gridOrigin = grid.mapToItem(panel, 0, 0);
        verify(pickerOrigin.x > gridOrigin.x);
        compare(pickerOrigin.x, gridOrigin.x + grid.width + 12);
        compare(picker.layoutDirection, Qt.RightToLeft);
        compare(grid.layoutDirection, Qt.RightToLeft);
        setSelection(panel, 1);
        panel.focusApplications();
        tryCompare(grid, "keyboardNavigationActive", true);
        selectionSpy.clear();
        keyClick(Qt.Key_Right);
        tryCompare(panel, "selectedApplicationIndex", 0);
        compare(lastArgument(selectionSpy), "org.example.Terminal.desktop");

        keyClick(Qt.Key_Left);
        tryCompare(panel, "selectedApplicationIndex", 1);
        compare(lastArgument(selectionSpy), "org.example.Editor.desktop");
        compare(panel.layoutDirection, Qt.RightToLeft);
        compare(grid.layoutDirection, Qt.RightToLeft);

        panel.catalogStatus = "degraded";
        panel.catalogErrorCode = "monitor-unavailable";
        wait(0);
        const retry = findChild(panel, "launcherRetryButton");
        const retryOrigin = retry.mapToItem(panel, 0, 0);
        verify(retryOrigin.x < panel.width / 2);
        verifyWithin(retry, panel);

        panel.layoutDirection = Qt.LeftToRight;
        wait(0);
        pickerOrigin = picker.mapToItem(panel, 0, 0);
        gridOrigin = grid.mapToItem(panel, 0, 0);
        verify(pickerOrigin.x < gridOrigin.x);
        compare(gridOrigin.x, pickerOrigin.x + picker.width + 12);
    }

    function test_pointerCategoriesTilesAndDeclaredActions() {
        const window = makeWindow();
        const panel = window.panel;
        const favorites = findChild(panel, "launcherCategory-favorites");
        const browser = findChild(
            panel,
            "launcherApplication-org.example.Browser.desktop"
        );
        const drawer = findChild(panel, "launcherActionDrawer");

        verify(favorites !== null);
        verify(browser !== null);
        verify(drawer !== null);
        categorySpy.clear();
        mouseClick(favorites);
        compare(categorySpy.count, 1);
        compare(lastArgument(categorySpy), "favorites");
        compare(panel.selectedCategoryId, "favorites");

        selectionSpy.clear();
        activateSpy.clear();
        mouseClick(browser);
        tryVerify(() => selectionSpy.count > 0);
        compare(lastArgument(selectionSpy), "org.example.Browser.desktop");
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0), "org.example.Browser.desktop");
        compare(lastArgument(activateSpy, 1), "");

        actionsSpy.clear();
        mouseClick(
            browser,
            browser.width / 2,
            browser.height / 2,
            Qt.RightButton
        );
        tryVerify(() => actionsSpy.count > 0);
        compare(lastArgument(actionsSpy), "org.example.Browser.desktop");
        tryCompare(drawer, "expanded", true);

        const primary = findChild(panel, "launcherAction-primary");
        const privateAction = findChild(
            panel,
            "launcherAction-private-window"
        );
        verify(primary !== null);
        verify(privateAction !== null);
        verify(primary.height >= 44);
        verify(privateAction.height >= 44);
        compare(primary.Accessible.role, Accessible.Button);
        compare(privateAction.Accessible.role, Accessible.Button);
        tryCompare(primary, "activeFocus", true);
        compare(primary.Accessible.checked, true);
        compare(privateAction.Accessible.checked, false);

        keyClick(Qt.Key_End);
        tryCompare(drawer, "currentActionIndex", actionFixture.length);
        tryCompare(privateAction, "activeFocus", true);
        compare(primary.Accessible.checked, false);
        compare(privateAction.Accessible.checked, true);

        keyClick(Qt.Key_Home);
        tryCompare(drawer, "currentActionIndex", 0);
        tryCompare(primary, "activeFocus", true);
        compare(primary.Accessible.checked, true);
        compare(privateAction.Accessible.checked, false);

        activateSpy.clear();
        mouseClick(privateAction);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0), "org.example.Browser.desktop");
        compare(lastArgument(activateSpy, 1), "private-window");
    }

    function test_actionDrawerKeyboardPendingAndEscapeRestoresGrid() {
        const window = makeWindow();
        const panel = window.panel;
        const grid = findChild(panel, "launcherApplicationGrid");
        const drawer = findChild(panel, "launcherActionDrawer");
        const actionProgress = findChild(panel, "launcherActionProgress");

        setSelection(panel, 0);
        panel.focusApplications();
        actionsSpy.clear();
        keyClick(Qt.Key_F10, Qt.ShiftModifier);
        tryVerify(() => actionsSpy.count > 0);
        compare(lastArgument(actionsSpy), "org.example.Terminal.desktop");
        tryCompare(drawer, "expanded", true);

        panel.actionsPending = true;
        compare(actionProgress.visible, true);
        panel.actionsPending = false;
        compare(actionProgress.visible, false);

        panel.actionErrorText = "Additional actions could not be loaded.";
        wait(0);
        verify(visibleCopy(drawer).indexOf(panel.actionErrorText) >= 0);
        panel.actionErrorText = "";

        activateSpy.clear();
        keyClick(Qt.Key_End);
        keyClick(Qt.Key_Space);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 0), "org.example.Terminal.desktop");
        compare(lastArgument(activateSpy, 1), "private-window");

        actionsSpy.clear();
        panel.focusApplications();
        keyClick(Qt.Key_Menu);
        tryCompare(drawer, "expanded", true);
        dismissSpy.clear();
        keyClick(Qt.Key_Escape);
        tryCompare(drawer, "expanded", false);
        compare(dismissSpy.count, 0);
        tryCompare(grid, "keyboardNavigationActive", true);
        keyClick(Qt.Key_Escape);
        compare(dismissSpy.count, 1);
    }

    function test_activationPendingAndFailurePreserveSelection() {
        const window = makeWindow();
        const panel = window.panel;
        const alert = findChild(panel, "launcherActivationAlert");
        const editor = findChild(
            panel,
            "launcherApplication-org.example.Editor.desktop"
        );

        setSelection(panel, 1);
        panel.activationPendingDesktopId = "org.example.Editor.desktop";
        wait(0);
        compare(editor.busy, true);
        compare(editor.enabled, false);
        compare(panel.selectedDesktopId, "org.example.Editor.desktop");
        compare(alert.visible, false);

        panel.activationPendingDesktopId = "";
        panel.activationStatus = "launch-rejected";
        wait(0);
        compare(alert.visible, true);
        compare(panel.selectedDesktopId, "org.example.Editor.desktop");
        compare(panel.selectedApplicationIndex, 1);
        verify(alert.Accessible.name.length > 0
            || alert.Accessible.description.length > 0);
        verify(visibleCopy(alert).length > 0);
        compare(dismissSpy.count, 0);

        panel.activationStatus = "accepted";
        wait(0);
        compare(alert.visible, false);
    }

    function test_compactLayoutAndReducedMotionRemainUsable() {
        const compactWindow = makeWindow(600, 700);
        const panel = compactWindow.panel;
        const picker = findChild(panel, "launcherCategoryPicker");
        const filter = findChild(panel, "launcherFilterInput");
        const grid = findChild(panel, "launcherApplicationGrid");
        const drawer = findChild(panel, "launcherActionDrawer");

        tryCompare(panel, "compact", true);
        compare(picker.compact, true);
        compare(panel.animationsEnabled, false);
        compare(picker.animationsEnabled, false);
        compare(grid.animationsEnabled, false);
        compare(drawer.animationsEnabled, false);
        verify(picker.x >= 0);
        verify(picker.width <= panel.width);
        verify(filter.x >= 0);
        verify(filter.width <= panel.width);
        verify(grid.x >= 0);
        verify(grid.width <= panel.width);

        panel.queryPending = true;
        tryCompare(findChild(panel, "launcherQueryProgress"), "visible", true);
        panel.queryPending = false;
        compare(findChild(panel, "launcherQueryProgress").visible, false);
        setSelection(panel, 0);
        panel.focusApplications();
        keyClick(Qt.Key_Menu);
        compare(drawer.expanded, true);
        keyClick(Qt.Key_Escape);
        compare(drawer.expanded, false);

        const wideWindow = makeWindow(1040, 760);
        tryCompare(wideWindow.panel, "compact", false);
        compare(
            findChild(wideWindow.panel, "launcherCategoryPicker").compact,
            false
        );
    }

    function test_exact360x420MinimumHasBoundedReachableControls() {
        const window = makeWindow(360, 420, 0);
        const panel = window.panel;
        const close = findChild(panel, "launcherCloseButton");
        const filter = findChild(panel, "launcherFilterInput");
        const picker = findChild(panel, "launcherCategoryPicker");
        const grid = findChild(panel, "launcherApplicationGrid");
        const drawer = findChild(panel, "launcherActionDrawer");

        compare(panel.width, 360);
        compare(panel.height, 420);
        compare(panel.compact, true);
        compare(panel.shortLayout, true);
        compare(grid.columnCount, 2);
        verifyWithin(close, panel);
        verifyWithin(filter, panel);
        verifyWithin(picker, panel);
        verifyWithin(grid, panel);
        verify(close.width >= 44 && close.height >= 44);
        verify(filter.height >= 44);
        verify(picker.height >= 44);

        setSelection(panel, 0);
        panel.focusApplications();
        keyClick(Qt.Key_End);
        tryCompare(
            panel,
            "selectedApplicationIndex",
            applicationFixture.length - 1
        );
        keyClick(Qt.Key_Home);
        tryCompare(panel, "selectedApplicationIndex", 0);
        keyClick(Qt.Key_Menu);
        tryCompare(drawer, "expanded", true);
        verifyWithin(drawer, panel);

        const primaryAction = findChild(panel, "launcherAction-primary");
        verifyWithin(primaryAction, drawer);
        verifyWithin(primaryAction, panel);

        panel.actionsPending = true;
        wait(0);
        const actionProgress = findChild(panel, "launcherActionProgress");
        compare(actionProgress.visible, true);
        verifyWithin(actionProgress, drawer);
        verifyWithin(actionProgress, panel);
        panel.actionsPending = false;

        panel.actionErrorText = "Additional actions could not be loaded.";
        wait(0);
        const actionError = exactTextItem(drawer, panel.actionErrorText);
        verify(actionError !== null);
        verifyWithin(actionError, drawer);
        verifyWithin(actionError, panel);
        panel.actionErrorText = "";

        activateSpy.clear();
        keyClick(Qt.Key_End);
        compare(drawer.currentActionIndex, actionFixture.length);
        keyClick(Qt.Key_Space);
        compare(activateSpy.count, 1);
        compare(lastArgument(activateSpy, 1), "private-window");

        keyClick(Qt.Key_Escape);
        tryCompare(drawer, "expanded", false);
        tryCompare(grid, "keyboardNavigationActive", true);
    }
}
