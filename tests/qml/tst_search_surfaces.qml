pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase

    name: "SearchSurfaces"
    when: windowShown

    readonly property var categories: [
        { categoryId: "all", name: "All", iconSource: "" },
        { categoryId: "favorites", name: "Favorites", iconSource: "" },
        { categoryId: "development", name: "Development", iconSource: "" },
        { categoryId: "internet", name: "Internet", iconSource: "" },
        { categoryId: "office", name: "Office", iconSource: "" },
        { categoryId: "graphics", name: "Graphics", iconSource: "" },
        { categoryId: "audio-video", name: "Audio & Video", iconSource: "" },
        { categoryId: "games", name: "Games", iconSource: "" },
        { categoryId: "system", name: "System", iconSource: "" },
        { categoryId: "utilities", name: "Utilities", iconSource: "" },
        { categoryId: "other", name: "Other", iconSource: "" }
    ]

    readonly property var applications: [
        {
            desktopId: "org.example.Editor.desktop",
            name: "Editor",
            genericName: "Text Editor",
            comment: "Edit files",
            iconSource: "",
            hasActions: true
        }
    ]

    readonly property var applicationResults: [
        {
            resultId: "request-8:application:0",
            resultKind: "application",
            title: "Editor",
            subtitle: "Text Editor",
            excerptText: "",
            iconSource: "",
            primaryActionId: "launch",
            primaryActionLabel: "Open",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Application"
        }
    ]

    readonly property var fileResults: [
        {
            resultId: "request-8:file:0",
            resultKind: "file",
            title: "Roadmap.md",
            subtitle: "Projects/HyprShelld",
            excerptText: "…native Searchd providers and privacy controls…",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open",
            secondaryActionId: "reveal",
            secondaryActionLabel: "Show in folder",
            badgeText: "Markdown"
        },
        {
            resultId: "request-8:file:1",
            resultKind: "file",
            title: "Release notes.odt",
            subtitle: "Documents",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open",
            secondaryActionId: "reveal",
            secondaryActionLabel: "Show in folder",
            badgeText: "Document"
        }
    ]

    readonly property var folderResults: [
        {
            resultId: "request-8:folder:0",
            resultKind: "folder",
            title: "HyprShelld",
            subtitle: "Projects",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open",
            primaryActionLabel: "Open folder",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Folder"
        }
    ]

    readonly property var settingsResults: [
        {
            resultId: "request-8:settings:0",
            resultKind: "settings",
            title: "Searchd",
            subtitle: "Experience and providers",
            excerptText: "",
            iconSource: "",
            primaryActionId: "open-settings",
            primaryActionLabel: "Open Settings",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Settings"
        }
    ]

    readonly property var webResults: [
        {
            resultId: "request-8:web:0",
            resultKind: "web",
            title: "Search DuckDuckGo for “roadmap”",
            subtitle: "Opens in the default browser",
            excerptText: "",
            iconSource: "",
            primaryActionId: "search-web",
            primaryActionLabel: "Search the web",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "DuckDuckGo"
        },
        {
            resultId: "request-8:web:invalid-second",
            resultKind: "web",
            title: "This second Web row must stay hidden",
            subtitle: "Fixture guard",
            excerptText: "",
            iconSource: "",
            primaryActionId: "search-web",
            primaryActionLabel: "Search the web",
            secondaryActionId: "",
            secondaryActionLabel: "",
            badgeText: "Guard"
        }
    ]

    Component {
        id: pickerWindowComponent

        Window {
            id: pickerWindow

            property alias picker: sourcePicker
            property bool echoRequests: true

            width: 680
            height: 100
            visible: true
            color: ShellTheme.canvas

            SearchSourcePicker {
                id: sourcePicker

                anchors.fill: parent
                anchors.margins: 16
                selectedSourceId: "applications"
                animationsEnabled: false
            }

            Connections {
                target: sourcePicker

                function onSourceRequested(sourceId) {
                    if (pickerWindow.echoRequests)
                        sourcePicker.selectedSourceId = sourceId;
                }
            }
        }
    }

    Component {
        id: launcherWindowComponent

        Window {
            id: launcherWindow

            property alias panel: launcherPanel

            width: 860
            height: 720
            visible: true
            color: ShellTheme.canvas

            LauncherPanel {
                id: launcherPanel

                anchors.fill: parent
                anchors.margins: 16
                categoryModel: testCase.categories
                applicationModel: testCase.applications
                actionModel: []
                fileModel: testCase.fileResults
                folderModel: testCase.folderResults
                settingsModel: testCase.settingsResults
                webModel: testCase.webResults
                shellBorderEnabled: true
                shellBorderWidth: 1
                selectedCategoryId: "all"
                selectedDesktopId: "org.example.Editor.desktop"
                selectedApplicationIndex: 0
                catalogStatus: "ready"
                fileStatus: "ready"
                folderStatus: "ready"
                settingsStatus: "ready"
                webStatus: "ready"
                animationsEnabled: false
            }

            Connections {
                target: launcherPanel

                function onSourceRequested(sourceId) {
                    launcherPanel.selectedSourceId = sourceId;
                    launcherPanel.selectedResultId = "";
                    launcherPanel.selectedResultIndex = -1;
                }

                function onFilterRequested(text) {
                    launcherPanel.filterText = text;
                }

                function onResultSelectionRequested(resultId, resultKind) {
                    launcherPanel.selectedResultId = resultId;
                    const rows = launcherPanel.activeResultModel;
                    for (let index = 0; index < rows.length; ++index) {
                        if (String(rows[index].resultId) === resultId) {
                            launcherPanel.selectedResultIndex = index;
                            return;
                        }
                    }
                    launcherPanel.selectedResultIndex = -1;
                }
            }
        }
    }

    Component {
        id: searchBarWindowComponent

        Window {
            id: searchWindow

            property alias panel: searchPanel
            property int panelMargin: 16

            width: 760
            height: 540
            visible: true
            color: ShellTheme.canvas

            SearchBarPanel {
                id: searchPanel

                anchors.fill: parent
                anchors.margins: searchWindow.panelMargin
                applicationModel: testCase.applicationResults
                fileModel: testCase.fileResults
                folderModel: testCase.folderResults
                webModel: testCase.webResults
                shellBorderEnabled: true
                shellBorderWidth: 1
                queryText: "roadmap"
                applicationResultsEnabled: true
                fileResultsEnabled: true
                folderResultsEnabled: true
                webResultsEnabled: true
                applicationStatus: "ready"
                fileStatus: "ready"
                folderStatus: "ready"
                webStatus: "ready"
                animationsEnabled: false
            }

            Connections {
                target: searchPanel

                function onQueryRequested(text) {
                    searchPanel.queryText = text;
                }

                function onResultSelectionRequested(resultId, resultKind) {
                    searchPanel.selectedResultId = resultId;
                    searchPanel.selectedResultKind = resultKind;
                }
            }
        }
    }

    SignalSpy {
        id: sourceSpy
        signalName: "sourceRequested"
    }

    SignalSpy {
        id: querySpy
        signalName: "queryRequested"
    }

    SignalSpy {
        id: activationSpy
        signalName: "resultActivationRequested"
    }

    SignalSpy {
        id: selectionSpy
        signalName: "resultSelectionRequested"
    }

    SignalSpy {
        id: retrySpy
        signalName: "retryRequested"
    }

    function attach(spy, target) {
        spy.target = target;
        spy.clear();
    }

    function detachSpies() {
        for (const spy of [sourceSpy, querySpy, activationSpy, selectionSpy,
                retrySpy]) {
            spy.target = null;
            spy.clear();
        }
    }

    function makePicker() {
        const window = createTemporaryObject(
            pickerWindowComponent,
            testCase
        );
        verify(window !== null);
        waitForRendering(window.picker);
        wait(0);
        attach(sourceSpy, window.picker);
        return window;
    }

    function makeLauncher(properties) {
        const window = createTemporaryObject(
            launcherWindowComponent,
            testCase,
            properties || {}
        );
        verify(window !== null);
        waitForRendering(window.panel);
        wait(0);
        attach(sourceSpy, window.panel);
        attach(activationSpy, window.panel);
        attach(selectionSpy, window.panel);
        return window;
    }

    function makeSearchBar(properties) {
        const window = createTemporaryObject(
            searchBarWindowComponent,
            testCase,
            properties || {}
        );
        verify(window !== null);
        waitForRendering(window.panel);
        wait(0);
        attach(querySpy, window.panel);
        attach(activationSpy, window.panel);
        attach(selectionSpy, window.panel);
        return window;
    }

    function cleanup() {
        detachSpies();
        ShellTheme.previewMode = "";
    }

    function test_fullSourcePickerIsClosedAndDeliberate() {
        const window = makePicker();
        const picker = window.picker;

        compare(picker.sourceIds, [
            "applications",
            "files",
            "folders",
            "settings",
            "web"
        ]);
        compare(picker.selectedSourceId, "applications");
        compare(picker.Accessible.role, Accessible.PageTabList);
        verify(findChild(picker, "searchSource-applications") !== null);
        verify(findChild(picker, "searchSource-files") !== null);
        verify(findChild(picker, "searchSource-folders") !== null);
        verify(findChild(picker, "searchSource-settings") !== null);
        verify(findChild(picker, "searchSource-web") !== null);
        compare(findChild(picker, "searchSource-all"), null);

        picker.focusSelected();
        keyClick(Qt.Key_Right);
        compare(sourceSpy.count, 1);
        compare(sourceSpy.signalArguments[0][0], "files");
        compare(picker.selectedSourceId, "files");

        picker.layoutDirection = Qt.RightToLeft;
        picker.selectedSourceId = "folders";
        picker.focusSelected();
        sourceSpy.clear();
        keyClick(Qt.Key_Right);
        compare(sourceSpy.count, 1);
        compare(sourceSpy.signalArguments[0][0], "files");
        compare(picker.selectedSourceId, "files");

        compare(
            findChild(picker, "searchSource-applications").Accessible.role,
            Accessible.PageTab
        );

        window.width = 600;
        picker.compact = true;
        wait(0);
        for (const sourceId of picker.sourceIds) {
            const label = findChild(
                picker,
                "searchSource-" + sourceId + "-label"
            );
            verify(label !== null);
            compare(label.truncated, false, sourceId);
        }
    }

    function test_fullLauncherScopesOneSelectedSource() {
        const window = makeLauncher();
        const panel = window.panel;
        const appGrid = findChild(panel, "launcherApplicationGrid");
        const appCategories = findChild(panel, "launcherCategoryPicker");
        const sourcePicker = findChild(panel, "searchSourcePicker");
        const genericList = findChild(panel, "searchResultList-applications");

        verify(sourcePicker !== null);
        verify(genericList !== null);
        compare(panel.selectedSourceId, "applications");
        compare(appGrid.visible, true);
        compare(appCategories.visible, true);
        compare(genericList.visible, false);

        mouseClick(findChild(sourcePicker, "searchSource-files"));
        tryCompare(panel, "selectedSourceId", "files");
        compare(appGrid.visible, false);
        compare(appCategories.visible, false);
        compare(genericList.visible, true);
        compare(genericList.sourceId, "files");
        compare(genericList.resultModel, fileResults);
        compare(genericList.effectiveCount, 2);
        compare(findChild(panel, "searchResult-file-request-8:file:0").visible, true);
        compare(findChild(panel, "searchResult-folder-request-8:folder:0"), null);

        const input = findChild(panel, "launcherFilterInput");
        tryCompare(input, "activeFocus", true);
        input.text = "r";
        input.textEdited();
        tryCompare(panel, "filterText", "r");
        compare(panel.selectedSourceId, "files");

        const firstFile = findChild(
            panel,
            "searchResult-file-request-8:file:0"
        );
        activationSpy.clear();
        mouseClick(firstFile);
        compare(activationSpy.count, 1);
        compare(
            activationSpy.signalArguments[0][0],
            "request-8:file:0"
        );
        compare(activationSpy.signalArguments[0][1], "file");
        compare(activationSpy.signalArguments[0][2], "open");
        verify(String(activationSpy.signalArguments[0]).indexOf("Projects") < 0);

        const revealFile = findChild(
            panel,
            "searchResult-file-request-8:file:0-secondary"
        );
        verify(revealFile !== null);
        mouseClick(revealFile);
        compare(activationSpy.count, 2);
        compare(
            activationSpy.signalArguments[1][0],
            "request-8:file:0"
        );
        compare(activationSpy.signalArguments[1][1], "file");
        compare(activationSpy.signalArguments[1][2], "reveal");

        mouseClick(findChild(sourcePicker, "searchSource-web"));
        tryCompare(panel, "selectedSourceId", "web");
        compare(genericList.sourceId, "web");
        compare(genericList.effectiveCount, 1);
        const secondWeb = findChild(
            panel,
            "searchResult-web-request-8:web:invalid-second"
        );
        verify(secondWeb !== null);
        compare(secondWeb.visible, false);
    }

    function test_fullApplicationsHonorsProviderToggle() {
        const window = makeLauncher();
        const panel = window.panel;
        const appGrid = findChild(panel, "launcherApplicationGrid");
        const appCategories = findChild(panel, "launcherCategoryPicker");
        const statusPane = findChild(panel, "launcherStatusPane");
        const input = findChild(panel, "launcherFilterInput");
        const sourcePicker = findChild(panel, "searchSourcePicker");

        panel.applicationResultsEnabled = false;
        wait(0);

        compare(panel.selectedSourceId, "applications");
        compare(panel.catalogUsable, false);
        compare(appGrid.visible, false);
        compare(appCategories.visible, false);
        compare(input.enabled, false);
        compare(statusPane.visible, true);
        compare(
            statusPane.Accessible.name,
            "Application results disabled"
        );
        verify(statusPane.Accessible.description.indexOf(
            "Searchd Settings"
        ) >= 0);

        mouseClick(findChild(sourcePicker, "searchSource-files"));
        tryCompare(panel, "selectedSourceId", "files");
        compare(input.enabled, true);
        compare(statusPane.visible, false);
    }

    function test_fullNonApplicationActivationFailureIsVisible() {
        const window = makeLauncher();
        const panel = window.panel;
        const sourcePicker = findChild(panel, "searchSourcePicker");
        const alert = findChild(panel, "launcherActivationAlert");

        mouseClick(findChild(sourcePicker, "searchSource-files"));
        tryCompare(panel, "selectedSourceId", "files");
        panel.resultActivationErrorText = "The file could not be opened.";
        wait(0);

        compare(alert.visible, true);
        compare(alert.Accessible.name, "Files activation failed");
        compare(
            alert.Accessible.description,
            "The file could not be opened."
        );

        mouseClick(findChild(sourcePicker, "searchSource-applications"));
        tryCompare(panel, "selectedSourceId", "applications");
        compare(alert.visible, false);
    }

    function test_fullKeyboardReachesOffscreenResults() {
        const window = makeLauncher({height: 520});
        const panel = window.panel;
        const rows = [];
        for (let index = 0; index < 40; ++index) {
            const row = Object.assign({}, testCase.fileResults[1]);
            row.resultId = "request-many:file:" + index;
            row.title = "File " + index;
            rows.push(row);
        }
        panel.fileModel = rows;
        panel.selectedSourceId = "files";
        const list = findChild(panel, "searchResultList-files");
        waitForRendering(list);
        panel.focusResults();
        keyClick(Qt.Key_End);
        tryCompare(panel, "selectedResultId", rows[39].resultId);
        const last = findChild(list,
            "searchResult-file-" + rows[39].resultId);
        verify(last !== null);
        tryCompare(last, "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 1);
        compare(activationSpy.signalArguments[0][0], rows[39].resultId);
        keyClick(Qt.Key_Home);
        tryCompare(panel, "selectedResultId", rows[0].resultId);
        for (let index = 1; index < 20; ++index) {
            keyClick(Qt.Key_Down);
            tryCompare(panel, "selectedResultId", rows[index].resultId);
        }
    }

    function test_fullSourceKeyboardKeepsFocus_data() {
        return [
            {tag: "ltr", direction: Qt.LeftToRight, nextKey: Qt.Key_Right},
            {tag: "rtl", direction: Qt.RightToLeft, nextKey: Qt.Key_Left}
        ];
    }

    function test_fullSourceKeyboardKeepsFocus(data) {
        const window = makeLauncher();
        const panel = window.panel;
        panel.layoutDirection = data.direction;
        const picker = findChild(panel, "searchSourcePicker");
        picker.focusSelected();
        tryCompare(picker, "activeFocus", true);
        for (const sourceId of ["files", "folders", "settings", "web"]) {
            keyClick(data.nextKey);
            wait(0);
            compare(panel.selectedSourceId, sourceId);
            compare(findChild(picker, "searchSourcePickerView").currentIndex,
                picker.sourceIndex(sourceId));
            compare(picker.activeFocus, true);
        }
        keyClick(Qt.Key_Tab);
        tryCompare(findChild(panel, "launcherFilterInput"),
            "activeFocus", true);
    }

    function test_fullQueryEnterDoesNotRepeatPendingActivation() {
        const window = makeLauncher();
        const panel = window.panel;
        panel.selectedSourceId = "files";
        panel.activationPendingResultId = fileResults[0].resultId;
        panel.focusFilter();
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 0);
        panel.activationPendingResultId = "";
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 1);
    }

    function test_queryFailuresHaveReachableRetryInBothModes() {
        const fullWindow = makeLauncher();
        const full = fullWindow.panel;
        full.selectedSourceId = "files";
        full.fileModel = [];
        full.fileErrorText = "The query could not be completed.";
        const list = findChild(full, "searchResultList-files");
        const fullRetry = findChild(list, "searchResultList-files-retry");
        verify(fullRetry !== null);
        compare(fullRetry.visible, true);
        attach(retrySpy, list);
        waitForRendering(fullRetry);
        mouseClick(fullRetry);
        compare(retrySpy.count, 1);
        full.fileQueryPending = true;
        compare(fullRetry.visible, false);

        const compactWindow = makeSearchBar();
        const compact = compactWindow.panel;
        compact.applicationModel = [];
        compact.applicationErrorText = "The query could not be completed.";
        const section = findChild(compact, "searchResultSection-applications");
        const compactRetry = findChild(section,
            "searchResultSection-applications-retry");
        verify(compactRetry !== null);
        compare(compactRetry.visible, true);
        attach(retrySpy, section);
        waitForRendering(compactRetry);
        mouseClick(compactRetry);
        compare(retrySpy.count, 1);
        compare(retrySpy.signalArguments[0][0], "applications");
        compact.applicationQueryPending = true;
        compare(compactRetry.visible, false);
        compare(activationSpy.count, 0);
    }

    function test_compactOrderIsFixedAndWebIsOneFinalRow() {
        const window = makeSearchBar();
        const panel = window.panel;
        const applicationsSection = findChild(
            panel,
            "searchResultSection-applications"
        );
        const filesSection = findChild(panel, "searchResultSection-files");
        const foldersSection = findChild(
            panel,
            "searchResultSection-folders"
        );
        const webSection = findChild(panel, "searchResultSection-web");

        compare(panel.providerOrder, [
            "applications",
            "files",
            "folders",
            "web"
        ]);
        verify(applicationsSection !== null);
        verify(filesSection !== null);
        verify(foldersSection !== null);
        verify(webSection !== null);
        compare(findChild(panel, "searchResultSection-settings"), null);
        verify(applicationsSection.y < filesSection.y);
        verify(filesSection.y < foldersSection.y);
        verify(foldersSection.y < webSection.y);
        compare(applicationsSection.resultModel, applicationResults);
        compare(filesSection.resultModel, fileResults);
        compare(foldersSection.resultModel, folderResults);
        compare(webSection.resultModel, webResults);
        compare(webSection.maxRows, 1);
        compare(webSection.effectiveCount, 1);

        const secondWeb = findChild(
            webSection,
            "searchResult-web-request-8:web:invalid-second"
        );
        verify(secondWeb !== null);
        compare(secondWeb.visible, false);
        verify(webSection.y > foldersSection.y);
    }

    function test_typingNeverActivatesWebAndExplicitRowDoes() {
        const window = makeSearchBar();
        const panel = window.panel;
        const query = findChild(panel, "searchBarQueryInput");
        const webRow = findChild(
            panel,
            "searchResult-web-request-8:web:0"
        );

        query.forceActiveFocus();
        keyClick(Qt.Key_A, Qt.ControlModifier);
        keyClick(Qt.Key_S);
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_F);
        keyClick(Qt.Key_E);
        tryCompare(panel, "queryText", "safe");
        verify(querySpy.count > 0);
        compare(activationSpy.count, 0);

        webRow.clicked();
        compare(activationSpy.count, 1);
        compare(
            activationSpy.signalArguments[0][0],
            "request-8:web:0"
        );
        compare(activationSpy.signalArguments[0][1], "web");
        compare(activationSpy.signalArguments[0][2], "search-web");
    }

    function test_keyboardMovesAcrossIndependentSections() {
        const window = makeSearchBar();
        const panel = window.panel;
        const query = findChild(panel, "searchBarQueryInput");
        const applicationRow = findChild(
            panel,
            "searchResult-application-request-8:application:0"
        );
        const firstFile = findChild(
            panel,
            "searchResult-file-request-8:file:0"
        );
        const folder = findChild(
            panel,
            "searchResult-folder-request-8:folder:0"
        );

        query.forceActiveFocus();
        keyClick(Qt.Key_Down);
        tryCompare(applicationRow, "activeFocus", true);
        keyClick(Qt.Key_Down);
        tryCompare(firstFile, "activeFocus", true);
        keyClick(Qt.Key_End);
        const secondFile = findChild(
            panel,
            "searchResult-file-request-8:file:1"
        );
        tryCompare(secondFile, "activeFocus", true);
        keyClick(Qt.Key_Down);
        tryCompare(folder, "activeFocus", true);
        verify(selectionSpy.count >= 3);
    }

    function test_compactRtlReducedMotionAndBorderGeometry() {
        const window = makeSearchBar({
            width: 360,
            height: 420,
            panelMargin: 0
        });
        const panel = window.panel;
        panel.layoutDirection = Qt.RightToLeft;
        panel.shellBorderWidth = 5;
        panel.animationsEnabled = false;
        wait(0);

        const body = findChild(panel, "searchBarBody");
        const content = findChild(panel, "searchBarContent");
        const query = findChild(panel, "searchBarQueryInput");
        const applicationSection = findChild(
            panel,
            "searchResultSection-applications"
        );
        const webSection = findChild(panel, "searchResultSection-web");

        compare(panel.compact, true);
        compare(panel.motionDuration, 0);
        compare(panel.renderedBorderWidth, 5);
        compare(body.x, 5);
        compare(body.y, 5);
        compare(body.width, 350);
        compare(body.height, 410);
        compare(content.x, 12);
        compare(content.y, 12);
        compare(query.height, 56);
        verify(query.width <= content.width);
        compare(applicationSection.layoutDirection, Qt.RightToLeft);
        compare(webSection.layoutDirection, Qt.RightToLeft);
        verify(applicationSection.y < webSection.y);
        compare(panel.Accessible.role, Accessible.Pane);
        verify(panel.Accessible.name.length > 0);
    }

    function test_providerFailureStaysInItsSection() {
        const window = makeSearchBar();
        const panel = window.panel;
        panel.fileStatus = "failed";
        panel.fileErrorText = "The local file index is unavailable.";
        wait(0);

        const applicationsSection = findChild(
            panel,
            "searchResultSection-applications"
        );
        const fileSection = findChild(panel, "searchResultSection-files");
        const folderSection = findChild(
            panel,
            "searchResultSection-folders"
        );
        const webSection = findChild(panel, "searchResultSection-web");
        compare(applicationsSection.usable, true);
        // Existing committed results remain valid after a replacement failure.
        compare(fileSection.usable, true);
        compare(folderSection.usable, true);
        compare(webSection.usable, true);
        verify(applicationsSection.y < fileSection.y);
        verify(fileSection.y < folderSection.y);
        verify(folderSection.y < webSection.y);

        panel.fileResultsEnabled = false;
        wait(0);
        compare(fileSection.visible, false);
        compare(applicationsSection.visible, true);
        compare(folderSection.visible, true);
        compare(webSection.visible, true);
    }

    function test_compactActivationFailureIsVisibleWithoutHidingResults() {
        const window = makeSearchBar();
        const panel = window.panel;
        const alert = findChild(panel, "searchBarActivationAlert");
        const results = findChild(panel, "searchBarResults");

        panel.activationErrorText = "The folder could not be opened.";
        wait(0);

        compare(alert.visible, true);
        compare(
            alert.Accessible.description,
            "The folder could not be opened."
        );
        compare(results.visible, true);
        verify(results.y > alert.y + alert.height);

        panel.activationErrorText = "";
        wait(0);
        compare(alert.visible, false);
        compare(results.y, 66);
    }

    function test_matchedExcerptExpandsOnlyItsResultRow() {
        const window = makeSearchBar();
        const panel = window.panel;
        const excerptRow = findChild(
            panel,
            "searchResult-file-request-8:file:0"
        );
        const regularRow = findChild(
            panel,
            "searchResult-file-request-8:file:1"
        );
        const excerpt = findChild(
            panel,
            "searchResult-file-request-8:file:0-excerpt"
        );

        compare(excerptRow.excerptText,
            "…native Searchd providers and privacy controls…");
        compare(excerptRow.height, 88);
        compare(regularRow.height, 64);
        compare(excerpt.visible, true);
        verify(excerptRow.Accessible.description.indexOf(
            "native Searchd providers"
        ) >= 0);

        panel.activationPendingResultId = "request-8:file:0";
        wait(0);
        compare(excerpt.visible, false);
        compare(excerptRow.height, 64);
    }

    function test_retainedFilesystemResults_data() {
        return [
            {tag: "updating", status: "updating"},
            {tag: "failed", status: "failed"}
        ];
    }

    function test_retainedFilesystemResults(data) {
        const fullWindow = makeLauncher();
        const full = fullWindow.panel;
        full.selectedSourceId = "files";
        full.fileStatus = data.status;
        full.filesystemResultsEnabled = true;
        const list = findChild(full, "searchResultList-files");
        compare(list.effectiveCount, 2);
        compare(list.usable, true);
        compare(findChild(list, "searchResultList-files-view").visible, true);
        compare(findChild(list, "searchResultList-files-error").visible, true);
        verify(list.statusMessage.includes("saved results")
            || list.statusMessage.includes("Saved results"));
        full.filesystemResultsEnabled = false;
        compare(list.usable, false);

        const compactWindow = makeSearchBar();
        const compact = compactWindow.panel;
        compact.fileStatus = data.status;
        const section = findChild(compact, "searchResultSection-files");
        compare(section.effectiveCount, 2);
        compare(section.usable, true);
        compare(section.rowAt(0).enabled, true);
        verify(section.stateText.includes("saved results"));
        compact.fileResultsEnabled = false;
        compare(section.usable, false);
        compare(section.rowAt(0).enabled, false);
    }

    function test_compactReturnActivatesFocusedResult_data() {
        const rows = [];
        for (const kind of ["application", "file", "folder", "web"]) {
            for (const key of [Qt.Key_Return, Qt.Key_Enter])
                rows.push({tag: kind + "-" + key, kind: kind, key: key});
        }
        return rows;
    }

    function test_queryEnterWaitsForEarlierProvider_data() {
        const rows = [];
        for (const provider of ["application", "file", "folder"]) {
            for (const key of [Qt.Key_Return, Qt.Key_Enter]) {
                for (const retained of [false, true]) {
                    rows.push({tag: provider + "-" + key + "-" + retained,
                        provider: provider, key: key, retained: retained});
                }
            }
        }
        return rows;
    }

    function test_queryEnterWaitsForEarlierProvider(data) {
        const window = makeSearchBar();
        const panel = window.panel;
        panel.applicationModel = [];
        panel.fileModel = [];
        panel.folderModel = [];
        const model = data.provider === "application" ? applicationResults
            : data.provider === "file" ? fileResults : folderResults;
        if (data.retained)
            panel[data.provider + "Model"] = model;
        panel[data.provider + "QueryPending"] = true;
        const query = findChild(panel, "searchBarQueryInput");
        query.forceActiveFocus();
        tryCompare(query, "activeFocus", true);
        keyClick(data.key);
        compare(activationSpy.count, 0);

        wait(20);
        panel[data.provider + "Model"] = model;
        panel[data.provider + "QueryPending"] = false;
        wait(20);
        compare(activationSpy.count, 0);
        keyClick(data.key);
        compare(activationSpy.count, 1);
        compare(activationSpy.signalArguments[0][1], data.provider);
        panel.activationPendingResultId = model[0].resultId;
        wait(0);
        keyClick(data.key);
        compare(activationSpy.count, 1);
    }

    function test_completedEmptyLocalProvidersPermitWebWithoutQueueing() {
        const window = makeSearchBar();
        const panel = window.panel;
        panel.applicationModel = [];
        panel.fileModel = [];
        panel.folderModel = [];
        panel.fileQueryPending = true;
        panel.focusQuery();
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 0);
        wait(20);
        panel.fileQueryPending = false;
        wait(20);
        compare(activationSpy.count, 0);
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 1);
        compare(activationSpy.signalArguments[0][1], "web");
    }

    function test_disabledAndLaterPendingProvidersDoNotBlockEarlierResult() {
        const window = makeSearchBar();
        const panel = window.panel;
        panel.applicationResultsEnabled = false;
        panel.applicationQueryPending = true;
        panel.folderQueryPending = true;
        panel.focusQuery();
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 1);
        compare(activationSpy.signalArguments[0][1], "file");
    }

    function test_explicitWebRowActivatesWhileLocalProvidersArePending() {
        const window = makeSearchBar();
        const panel = window.panel;
        panel.applicationQueryPending = true;
        panel.fileQueryPending = true;
        panel.folderQueryPending = true;
        const webRow = findChild(panel, "searchResult-web-request-8:web:0");
        webRow.forceActiveFocus();
        tryCompare(webRow, "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(activationSpy.count, 1);
        compare(activationSpy.signalArguments[0][1], "web");
        panel.applicationQueryPending = false;
        panel.fileQueryPending = false;
        panel.folderQueryPending = false;
        wait(20);
        compare(activationSpy.count, 1);
    }

    function test_compactReturnActivatesFocusedResult(data) {
        const window = makeSearchBar();
        const panel = window.panel;
        wait(0);
        const row = findChild(panel,
            "searchResult-" + data.kind + "-request-8:" + data.kind + ":0");
        verify(row !== null);
        row.forceActiveFocus();
        tryCompare(row, "activeFocus", true);
        activationSpy.clear();
        keyClick(data.key);
        compare(activationSpy.count, 1);
        compare(activationSpy.signalArguments[0][0], row.resultId);
        compare(activationSpy.signalArguments[0][1], data.kind);
    }

    function test_requestBoundPendingStateIsScopedToOneResult() {
        const window = makeSearchBar();
        const panel = window.panel;
        const applicationRow = findChild(
            panel,
            "searchResult-application-request-8:application:0"
        );
        const fileRow = findChild(
            panel,
            "searchResult-file-request-8:file:0"
        );
        const otherFileRow = findChild(
            panel,
            "searchResult-file-request-8:file:1"
        );

        panel.activationPendingResultId = "request-8:file:0";
        wait(0);
        compare(applicationRow.busy, false);
        compare(fileRow.busy, true);
        compare(fileRow.enabled, false);
        compare(otherFileRow.busy, false);
        compare(otherFileRow.enabled, true);

        panel.activationPendingResultId = "";
        panel.fileQueryPending = true;
        wait(0);
        compare(fileRow.busy, false);
        compare(fileRow.enabled, false);
        compare(otherFileRow.busy, false);
        compare(otherFileRow.enabled, false);
        compare(applicationRow.enabled, true);
    }
}
