pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase

    name: "LauncherSettingsPage"
    when: windowShown

    readonly property var applications: [
        {
            desktopId: "org.example.Terminal.desktop",
            name: "Terminal",
            genericName: "Terminal Emulator",
            comment: "Run commands",
            iconSource: ""
        },
        {
            desktopId: "org.example.Editor.desktop",
            name: "Text Editor",
            genericName: "Source editor",
            comment: "Edit text files",
            iconSource: ""
        },
        {
            desktopId: "org.example.Browser.desktop",
            name: "Web Browser",
            genericName: "Browser",
            comment: "Browse the web",
            iconSource: ""
        }
    ]

    Component {
        id: windowComponent

        Window {
            id: host

            property alias page: launcherPage
            property var authorityFavorites: [
                "org.example.Terminal.desktop",
                "org.example.Missing.desktop"
            ]
            property var catalogApplications: testCase.applications
            property string defaultSurfaceMode: "full-launcher"
            property bool applicationResultsEnabled: true
            property bool webResultsEnabled: true
            property string webEngine: "duckduckgo"
            property bool filesystemEnabled: false
            property var filesystemRoots: []
            property bool filesystemIncludeHidden: false
            property bool filesystemFollowSymlinks: false
            property bool filesystemIncludeNestedMounts: false
            property bool filesystemAllowRemoteFilesystems: false
            property bool filesystemSearchTextAndMarkupContents: false
            property bool filesystemSearchSourceCodeContents: false
            property bool filesystemSearchDocumentContents: false
            property bool filesystemSearchDocumentProperties: false
            property bool filesystemSearchMediaMetadata: false
            property bool filesystemSearchEmbeddedGpsLocation: false
            property bool filesystemSearchUserExtendedAttributes: false
            property int filesystemMaximumExtractedInputSizeMiB: 5
            property bool filesystemShowMatchedExcerpts: false
            property string filesystemRuntimeStatus: "off"
            property string filesystemRuntimeErrorCode: "none"
            property var filesystemRuntimeConfigRevision: 0
            property string searchConfigurationRevisionToken: "0"
            property var filesystemRuntimeGeneration: 0
            property var filesystemRuntimeIndexedFiles: 0
            property var filesystemRuntimeIndexedFolders: 0
            property var filesystemRuntimeIndexedContentFiles: 0
            property var filesystemRuntimeIndexedMetadataFiles: 0
            property var filesystemRuntimeIndexSizeBytes: 0
            property var filesystemRuntimeLastSuccessMilliseconds: -1
            property var filesystemRuntimeSkippedCounts: []
            property var filesystemRuntimeRootHealth: []
            property bool filesystemRuntimeResultsEnabled: false
            property bool filesystemMaintenancePending: false
            property string filesystemMaintenanceAction: ""
            property string filesystemMaintenanceStatus: "idle"
            property string filesystemMaintenanceErrorText: ""
            property bool settingsAvailable: true
            property bool settingsBusy: false
            property bool surfaceOpenAvailable: true
            property bool surfaceOpenBusy: false
            property string surfaceOpenPendingMode: ""
            property string surfaceOpenErrorText: ""
            property string filesystemOperationError: ""
            property string filesystemIndexingOperationError: ""
            property bool pageAnimationsEnabled: false
            property int pageDirection: Qt.LeftToRight

            width: 1040
            height: 820
            visible: true

            Settings.LauncherSettingsPage {
                id: launcherPage

                anchors.fill: parent
                favoriteDesktopIds: host.authorityFavorites
                applicationModel: host.catalogApplications
                catalogStatus: "ready"
                shellBorderEnabled: true
                shellBorderWidth: 1
                searchDefaultSurfaceMode: host.defaultSurfaceMode
                searchApplicationResultsEnabled:
                    host.applicationResultsEnabled
                searchWebResultsEnabled: host.webResultsEnabled
                searchWebEngine: host.webEngine
                searchFilesystemEnabled: host.filesystemEnabled
                searchFilesystemRoots: host.filesystemRoots
                searchFilesystemIncludeHidden:
                    host.filesystemIncludeHidden
                searchFilesystemFollowSymlinks:
                    host.filesystemFollowSymlinks
                searchFilesystemIncludeNestedMounts:
                    host.filesystemIncludeNestedMounts
                searchFilesystemAllowRemoteFilesystems:
                    host.filesystemAllowRemoteFilesystems
                searchFilesystemSearchTextAndMarkupContents:
                    host.filesystemSearchTextAndMarkupContents
                searchFilesystemSearchSourceCodeContents:
                    host.filesystemSearchSourceCodeContents
                searchFilesystemSearchDocumentContents:
                    host.filesystemSearchDocumentContents
                searchFilesystemSearchDocumentProperties:
                    host.filesystemSearchDocumentProperties
                searchFilesystemSearchMediaMetadata:
                    host.filesystemSearchMediaMetadata
                searchFilesystemSearchEmbeddedGpsLocation:
                    host.filesystemSearchEmbeddedGpsLocation
                searchFilesystemSearchUserExtendedAttributes:
                    host.filesystemSearchUserExtendedAttributes
                searchFilesystemMaximumExtractedInputSizeMiB:
                    host.filesystemMaximumExtractedInputSizeMiB
                searchFilesystemShowMatchedExcerpts:
                    host.filesystemShowMatchedExcerpts
                searchFilesystemStatus: host.filesystemRuntimeStatus
                searchFilesystemErrorCode:
                    host.filesystemRuntimeErrorCode
                searchFilesystemConfigRevision:
                    host.filesystemRuntimeConfigRevision
                searchConfigurationRevisionToken:
                    host.searchConfigurationRevisionToken
                searchFilesystemGeneration:
                    host.filesystemRuntimeGeneration
                searchFilesystemIndexedFiles:
                    host.filesystemRuntimeIndexedFiles
                searchFilesystemIndexedFolders:
                    host.filesystemRuntimeIndexedFolders
                searchFilesystemIndexedContentFiles:
                    host.filesystemRuntimeIndexedContentFiles
                searchFilesystemIndexedMetadataFiles:
                    host.filesystemRuntimeIndexedMetadataFiles
                searchFilesystemIndexSizeBytes:
                    host.filesystemRuntimeIndexSizeBytes
                searchFilesystemLastSuccessMilliseconds:
                    host.filesystemRuntimeLastSuccessMilliseconds
                searchFilesystemSkippedCounts:
                    host.filesystemRuntimeSkippedCounts
                searchFilesystemRootHealth:
                    host.filesystemRuntimeRootHealth
                searchFilesystemResultsEnabled:
                    host.filesystemRuntimeResultsEnabled
                searchFilesystemMaintenancePending:
                    host.filesystemMaintenancePending
                searchFilesystemMaintenanceAction:
                    host.filesystemMaintenanceAction
                searchFilesystemMaintenanceStatus:
                    host.filesystemMaintenanceStatus
                searchFilesystemMaintenanceErrorText:
                    host.filesystemMaintenanceErrorText
                catalogGeneration: 7
                catalogFilterText: ""
                configAvailable: host.settingsAvailable
                operationBusy: host.settingsBusy
                surfaceOpenAvailable: host.surfaceOpenAvailable
                surfaceOpenBusy: host.surfaceOpenBusy
                surfaceOpenPendingMode: host.surfaceOpenPendingMode
                surfaceOpenErrorText: host.surfaceOpenErrorText
                filesystemOperationErrorText:
                    host.filesystemOperationError
                filesystemIndexingOperationErrorText:
                    host.filesystemIndexingOperationError
                active: false
                animationsEnabled: host.pageAnimationsEnabled
                layoutDirection: host.pageDirection
                currentSection: "applications"
            }
        }
    }

    SignalSpy {
        id: saveSpy
        signalName: "saveRequested"
    }

    SignalSpy {
        id: resetSpy
        signalName: "resetRequested"
    }

    SignalSpy {
        id: filterSpy
        signalName: "filterRequested"
    }

    SignalSpy {
        id: beginSpy
        signalName: "sessionBeginRequested"
    }

    SignalSpy {
        id: endSpy
        signalName: "sessionEndRequested"
    }

    SignalSpy {
        id: sharedBorderSettingsSpy
        signalName: "sharedBorderSettingsRequested"
    }

    SignalSpy {
        id: searchExperienceSpy
        signalName: "searchExperienceRequested"
    }

    SignalSpy {
        id: openFullLauncherSpy
        signalName: "openFullLauncherRequested"
    }

    SignalSpy {
        id: openSearchBarSpy
        signalName: "openSearchBarRequested"
    }

    SignalSpy {
        id: resetSearchExperienceSpy
        signalName: "resetSearchExperienceRequested"
    }

    SignalSpy {
        id: searchFilesystemSpy
        signalName: "searchFilesystemRequested"
    }

    SignalSpy {
        id: resetSearchFilesystemSpy
        signalName: "resetSearchFilesystemRequested"
    }

    SignalSpy {
        id: searchFilesystemIndexingSpy
        signalName: "searchFilesystemIndexingRequested"
    }

    SignalSpy {
        id: retrySearchFilesystemIndexSpy
        signalName: "retrySearchFilesystemIndexRequested"
    }

    SignalSpy {
        id: rescanSearchFilesystemIndexSpy
        signalName: "rescanSearchFilesystemIndexRequested"
    }

    SignalSpy {
        id: rebuildSearchFilesystemIndexSpy
        signalName: "rebuildSearchFilesystemIndexRequested"
    }

    SignalSpy {
        id: deleteSearchFilesystemIndexSpy
        signalName: "deleteSearchFilesystemIndexRequested"
    }

    function createWindow(properties) {
        const window = createTemporaryObject(
            windowComponent,
            testCase,
            properties || {}
        );
        verify(window !== null);
        waitForRendering(window.page);
        wait(0);
        saveSpy.target = window.page;
        resetSpy.target = window.page;
        filterSpy.target = window.page;
        beginSpy.target = window.page;
        endSpy.target = window.page;
        sharedBorderSettingsSpy.target = window.page;
        searchExperienceSpy.target = window.page;
        openFullLauncherSpy.target = window.page;
        openSearchBarSpy.target = window.page;
        resetSearchExperienceSpy.target = window.page;
        searchFilesystemSpy.target = window.page;
        resetSearchFilesystemSpy.target = window.page;
        searchFilesystemIndexingSpy.target = window.page;
        retrySearchFilesystemIndexSpy.target = window.page;
        rescanSearchFilesystemIndexSpy.target = window.page;
        rebuildSearchFilesystemIndexSpy.target = window.page;
        deleteSearchFilesystemIndexSpy.target = window.page;
        saveSpy.clear();
        resetSpy.clear();
        filterSpy.clear();
        beginSpy.clear();
        endSpy.clear();
        sharedBorderSettingsSpy.clear();
        searchExperienceSpy.clear();
        openFullLauncherSpy.clear();
        openSearchBarSpy.clear();
        resetSearchExperienceSpy.clear();
        searchFilesystemSpy.clear();
        resetSearchFilesystemSpy.clear();
        searchFilesystemIndexingSpy.clear();
        retrySearchFilesystemIndexSpy.clear();
        rescanSearchFilesystemIndexSpy.clear();
        rebuildSearchFilesystemIndexSpy.clear();
        deleteSearchFilesystemIndexSpy.clear();
        return window;
    }

    function cleanup() {
        saveSpy.target = null;
        resetSpy.target = null;
        filterSpy.target = null;
        beginSpy.target = null;
        endSpy.target = null;
        sharedBorderSettingsSpy.target = null;
        searchExperienceSpy.target = null;
        openFullLauncherSpy.target = null;
        openSearchBarSpy.target = null;
        resetSearchExperienceSpy.target = null;
        searchFilesystemSpy.target = null;
        resetSearchFilesystemSpy.target = null;
        searchFilesystemIndexingSpy.target = null;
        retrySearchFilesystemIndexSpy.target = null;
        rescanSearchFilesystemIndexSpy.target = null;
        rebuildSearchFilesystemIndexSpy.target = null;
        deleteSearchFilesystemIndexSpy.target = null;
    }

    function clickItem(item) {
        verify(item !== null);
        // A layout pass can move the button after scrolling. Reveal it again
        // until its click position is inside every clipping ancestor.
        tryVerify(() => {
            for (let ancestor = item.parent; ancestor; ancestor = ancestor.parent) {
                if (typeof ancestor.contentY !== "number"
                        || typeof ancestor.contentHeight !== "number")
                    continue;
                const position = item.mapToItem(ancestor, 0, 0);
                const origin = ancestor.originY || 0;
                const shift = position.y < 0 ? position.y
                    : Math.max(0, position.y + item.height - ancestor.height);
                ancestor.contentY = Math.max(origin, Math.min(
                    origin + Math.max(0, ancestor.contentHeight - ancestor.height),
                    ancestor.contentY + shift
                ));
                wait(0);
            }
            for (let ancestor = item.parent; ancestor; ancestor = ancestor.parent) {
                if (!ancestor.clip)
                    continue;
                const center = item.mapToItem(
                    ancestor, item.width / 2, item.height / 2
                );
                if (!(center.x >= 0 && center.x < ancestor.width
                        && center.y >= 0 && center.y < ancestor.height))
                    return false;
            }
            return true;
        }, 5000, "Click target outside viewport: " + item.objectName);
        mouseClick(item, item.width / 2, item.height / 2);
    }

    function test_pickerDelaysFilteringWithoutDelayingCatalogState() {
        const window = createWindow({catalogApplications: []});
        const page = window.page;
        page.active = true;
        const busy = findChild(page, "launcherPickerBusy");
        const empty = findChild(page, "launcherPickerEmpty");
        verify(busy !== null);
        verify(empty !== null);
        page.catalogFilterText = "no matches";
        wait(0);
        compare(empty.visible, true);
        page.queryPending = true;
        for (const text of ["z", "zz", "zzz", "zzzz"]) {
            page.catalogFilterText = text;
            wait(50);
            compare(busy.visible, false);
            compare(empty.visible, true);
        }
        tryCompare(busy, "visible", true, 500);
        compare(empty.visible, false);
        page.queryPending = false;
        compare(busy.visible, false);
        compare(empty.visible, true);
        page.queryPending = true;
        page.catalogFilterText = "";
        compare(empty.visible, false);
        compare(busy.visible, false);
        page.queryPending = false;
        compare(empty.visible, true);
        page.refreshPending = true;
        compare(busy.visible, true);
        page.refreshPending = false;
        page.catalogStatus = "initializing";
        compare(busy.visible, true);
    }

    function test_preservesAndSurfacesMissingDesktopIds() {
        const window = createWindow();
        const page = window.page;

        compare(page.draftFavoriteDesktopIds.length, 2);
        compare(
            String(page.draftFavoriteDesktopIds[1]),
            "org.example.Missing.desktop"
        );
        tryCompare(page, "fullCatalogObserved", true);
        compare(page.missingFavoriteCount, 1);

        const missingRow = findChild(
            page,
            "launcherFavoriteRow-org.example.Missing.desktop"
        );
        verify(missingRow !== null);
        const repair = findChild(page, "repairLauncherFavorite-1");
        verify(repair !== null);
        compare(repair.visible, true);

        window.destroy();
    }

    function test_sharedBorderStatusUsesThemeRoleAndRoutesToSingleWriter() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("experience");
        wait(0);
        const card = findChild(page, "launcherSharedBorderCard");
        const swatch = findChild(page, "launcherSharedBorderSwatch");
        const status = findChild(page, "launcherSharedBorderStatus");
        const description = findChild(
            page,
            "launcherSharedBorderDescription"
        );
        const open = findChild(page, "openSharedBorderSettingsButton");
        verify(card !== null);
        verify(swatch !== null);
        verify(status !== null);
        verify(description !== null);
        verify(open !== null);
        compare(card.visible, true);
        verify(open.width > 0);
        compare(page.renderedShellBorderWidth, 1);
        compare(status.text, "On · 1 px · Theme color");
        compare(swatch.color, ShellTheme.shellBorder);
        verify(String(description.text).includes("padding stays unchanged"));

        open.clicked();
        compare(sharedBorderSettingsSpy.count, 1);

        page.shellBorderWidth = 5;
        compare(page.renderedShellBorderWidth, 5);
        compare(status.text, "On · 5 px · Theme color");
        page.shellBorderEnabled = false;
        compare(page.renderedShellBorderWidth, 0);
        compare(status.text, "Off · 5 px retained");

        window.destroy();
    }

    function test_addReorderRemoveAndSaveExactOrder() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        tryCompare(page, "fullCatalogObserved", true);

        clickItem(findChild(
            page,
            "launcherApplicationChoice-org.example.Editor.desktop"
        ));
        compare(page.draftFavoriteDesktopIds.length, 2);
        compare(
            String(page.draftFavoriteDesktopIds[1]),
            "org.example.Editor.desktop"
        );
        compare(page.draftDirty, true);

        clickItem(findChild(page, "moveLauncherFavoriteUp-1"));
        compare(
            String(page.draftFavoriteDesktopIds[0]),
            "org.example.Editor.desktop"
        );

        clickItem(findChild(page, "removeLauncherFavorite-1"));
        compare(page.draftFavoriteDesktopIds.length, 1);
        compare(
            String(page.draftFavoriteDesktopIds[0]),
            "org.example.Editor.desktop"
        );

        page.submitSave();
        compare(saveSpy.count, 1);
        const submitted = saveSpy.signalArguments[0][0];
        compare(submitted.length, 1);
        compare(String(submitted[0]), "org.example.Editor.desktop");

        window.destroy();
    }

    function test_duplicateAndLimitAreSafe() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        tryCompare(page, "fullCatalogObserved", true);

        page.chooseApplication("org.example.Terminal.desktop");
        compare(page.draftFavoriteDesktopIds.length, 1);
        verify(page.localOperationError.includes("already"));

        page.maximumFavorites = 1;
        page.chooseApplication("org.example.Editor.desktop");
        compare(page.draftFavoriteDesktopIds.length, 1);
        verify(page.localOperationError.includes("limit"));

        window.destroy();
    }

    function test_missingFavoriteCanBeRepairedInPlace() {
        const window = createWindow();
        const page = window.page;
        tryCompare(page, "fullCatalogObserved", true);

        clickItem(findChild(page, "repairLauncherFavorite-1"));
        compare(page.pickerMode, "replace");
        compare(page.replacementIndex, 1);

        clickItem(findChild(
            page,
            "launcherApplicationChoice-org.example.Editor.desktop"
        ));
        compare(page.pickerMode, "add");
        compare(page.replacementIndex, -1);
        compare(
            String(page.draftFavoriteDesktopIds[1]),
            "org.example.Editor.desktop"
        );
        compare(page.missingFavoriteCount, 0);

        window.destroy();
    }

    function test_externalChangeRequiresExplicitConflictChoice() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        page.chooseApplication("org.example.Editor.desktop");
        compare(page.draftDirty, true);

        window.authorityFavorites = ["org.example.Browser.desktop"];
        tryCompare(page, "externalChangeWhileEditing", true);
        compare(page.saveEnabled, false);
        compare(page.draftFavoriteDesktopIds.length, 2);

        page.keepDraftAgainstExternal();
        compare(page.externalChangeWhileEditing, false);
        compare(page.draftDirty, true);
        compare(
            String(page.trustedFavoriteDesktopIds[0]),
            "org.example.Browser.desktop"
        );

        window.authorityFavorites = ["org.example.Editor.desktop"];
        tryCompare(page, "externalChangeWhileEditing", true);
        page.loadExternalFavorites();
        compare(page.externalChangeWhileEditing, false);
        compare(page.draftDirty, false);
        compare(page.draftFavoriteDesktopIds.length, 1);
        compare(
            String(page.draftFavoriteDesktopIds[0]),
            "org.example.Editor.desktop"
        );

        window.destroy();
    }

    function test_operationFailureKeepsDraftAndResetIsExplicit() {
        const window = createWindow({
            authorityFavorites: ["org.example.Terminal.desktop"]
        });
        const page = window.page;
        page.chooseApplication("org.example.Editor.desktop");
        page.submitSave();
        compare(saveSpy.count, 1);
        compare(page.pendingOperation, "save");

        page.operationErrorText = "Permission denied";
        tryCompare(page, "pendingOperation", "");
        compare(page.draftDirty, true);
        compare(page.localOperationError, "Permission denied");

        page.operationErrorText = "";
        page.submitReset();
        compare(resetSpy.count, 1);
        compare(page.pendingOperation, "reset");

        window.destroy();
    }

    function test_searchdSectionsAndDefaultInterfaceAreExplicit() {
        const window = createWindow();
        const page = window.page;
        verify(page.selectSection("experience"));

        const title = findChild(page, "searchdPageTitle");
        const experience = findChild(page, "searchdSection-experience");
        const applications = findChild(page, "searchdSection-applications");
        const files = findChild(page, "searchdSection-files");
        const web = findChild(page, "searchdSection-web");
        const fullLauncher = findChild(page, "searchdDefaultFullLauncher");
        const searchBar = findChild(page, "searchdDefaultSearchBar");
        const order = findChild(page, "searchdCompactOrder");
        verify(title !== null);
        verify(experience !== null);
        verify(applications !== null);
        verify(files !== null);
        verify(web !== null);
        verify(fullLauncher !== null);
        verify(searchBar !== null);
        verify(order !== null);
        compare(title.text, "Search & launcher");
        compare(experience.Accessible.role, Accessible.PageTab);
        verify(order.text.includes(
            "Applications  →  Files  →  Folders  →  Web"
        ));

        clickItem(searchBar);
        compare(searchExperienceSpy.count, 1);
        let argumentsList = searchExperienceSpy.signalArguments[0];
        compare(String(argumentsList[0]), "search-bar");
        compare(Boolean(argumentsList[1]), true);
        compare(Boolean(argumentsList[2]), true);
        compare(String(argumentsList[3]), "duckduckgo");

        page.searchDefaultSurfaceMode = "search-bar";
        clickItem(findChild(page, "resetSearchdExperienceButton"));
        compare(resetSearchExperienceSpy.count, 1);

        window.destroy();
    }

    function test_actionLinksRevealButtonsWithoutLaunching() {
        const window = createWindow();
        const page = window.page;
        window.width = 480;
        window.height = 360;
        verify(page.selectSection("experience"));
        const viewport = findChild(page, "searchdSettingsScroll").contentItem;
        for (const available of [true, false]) {
            window.surfaceOpenAvailable = available;
            for (const [anchor, name] of [
                ["open-full-launcher", "openSearchdFullLauncherButton"],
                ["open-search-bar", "openSearchdSearchBarButton"]
            ]) {
                viewport.contentY = 0;
                wait(50);
                page.revealAction(anchor);
                const button = findChild(page, name);
                tryVerify(() => {
                    const y = button.mapToItem(viewport, 0, 0).y;
                    return y >= 0 && y + button.height <= viewport.height;
                });
                if (available)
                    tryCompare(button, "activeFocus", true);
            }
        }
        compare(openFullLauncherSpy.count, 0);
        compare(openSearchBarSpy.count, 0);
        window.destroy();
    }

    function test_explicitSurfaceActionsAreIndependentAndReportState() {
        const window = createWindow();
        const page = window.page;
        verify(page.selectSection("experience"));
        wait(0);

        const fullLauncher = findChild(
            page, "openSearchdFullLauncherButton"
        );
        const searchBar = findChild(page, "openSearchdSearchBarButton");
        verify(fullLauncher !== null);
        verify(searchBar !== null);
        compare(fullLauncher.enabled, true);
        compare(searchBar.enabled, true);

        clickItem(fullLauncher);
        compare(openFullLauncherSpy.count, 1);
        compare(openSearchBarSpy.count, 0);
        compare(searchExperienceSpy.count, 0);

        clickItem(searchBar);
        compare(openFullLauncherSpy.count, 1);
        compare(openSearchBarSpy.count, 1);
        compare(searchExperienceSpy.count, 0);

        window.surfaceOpenBusy = true;
        window.surfaceOpenPendingMode = "search-bar";
        wait(0);
        compare(fullLauncher.enabled, false);
        compare(searchBar.enabled, false);
        compare(searchBar.text, "Opening Search bar…");

        window.surfaceOpenBusy = false;
        window.surfaceOpenPendingMode = "";
        window.surfaceOpenErrorText = "Hyprland rejected the request.";
        wait(0);
        const error = findChild(page, "searchdSurfaceOpenError");
        verify(error !== null);
        compare(error.visible, true);
        compare(error.text, "Hyprland rejected the request.");

        window.surfaceOpenErrorText = "";
        window.surfaceOpenAvailable = false;
        wait(0);
        compare(fullLauncher.enabled, false);
        compare(searchBar.enabled, false);
        verify(error.text.includes("active Hyprland session"));

        window.destroy();
    }

    function test_applicationProviderTogglePreservesFavoritesEditor() {
        const window = createWindow();
        const page = window.page;
        const toggle = findChild(page, "searchdApplicationResultsEnabled");
        const favorites = findChild(page, "launcherFavoritesCard");
        verify(toggle !== null);
        verify(favorites !== null);
        compare(toggle.checked, true);

        clickItem(toggle);
        compare(searchExperienceSpy.count, 1);
        const argumentsList = searchExperienceSpy.signalArguments[0];
        compare(String(argumentsList[0]), "full-launcher");
        compare(Boolean(argumentsList[1]), false);
        compare(favorites.visible, true);

        window.destroy();
    }

    function test_webEngineListAndActivationOnlyCopyAreComplete() {
        const window = createWindow();
        const page = window.page;
        verify(page.selectSection("web"));
        const picker = findChild(page, "searchdWebEngine");
        const toggle = findChild(page, "searchdWebResultsEnabled");
        verify(picker !== null);
        verify(toggle !== null);
        compare(picker.count, 10);
        const expected = [
            "DuckDuckGo", "Google", "Microsoft Bing", "Brave Search",
            "Startpage", "Ecosia", "Yahoo", "Qwant", "Kagi", "Mojeek"
        ];
        for (let index = 0; index < expected.length; ++index)
            compare(picker.textAt(index), expected[index]);
        compare(picker.currentIndex, 0);

        picker.activated(3);
        compare(searchExperienceSpy.count, 1);
        const argumentsList = searchExperienceSpy.signalArguments[0];
        compare(String(argumentsList[3]), "brave");

        window.destroy();
    }

    function test_filesystemDraftIsOrderedBoundedAndAtomic() {
        const window = createWindow();
        const page = window.page;
        verify(page.selectSection("files"));
        const filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);
        compare(filesystem.draftEnabled, false);
        compare(filesystem.draftRoots.length, 0);
        compare(filesystem.draftIncludeHidden, false);
        compare(filesystem.draftFollowSymlinks, false);
        compare(filesystem.draftIncludeNestedMounts, false);
        compare(filesystem.draftAllowRemoteFilesystems, false);

        verify(filesystem.addRootPath("/home/test/Documents"));
        verify(filesystem.addRootPath("/home/test/Projects"));
        verify(filesystem.addExclusion(1, ".git"));
        verify(filesystem.addExclusion(1, "private/generated"));
        filesystem.moveRoot(1, 0);
        filesystem.draftEnabled = true;
        filesystem.draftIncludeHidden = true;
        filesystem.draftFollowSymlinks = true;
        filesystem.draftIncludeNestedMounts = true;
        filesystem.draftAllowRemoteFilesystems = true;
        compare(filesystem.draftValid, true);
        compare(filesystem.saveEnabled, true);
        filesystem.submitSave();

        compare(searchFilesystemSpy.count, 1);
        const argumentsList = searchFilesystemSpy.signalArguments[0];
        compare(Boolean(argumentsList[0]), true);
        const roots = argumentsList[1];
        compare(roots.length, 2);
        compare(String(roots[0].path), "/home/test/Projects");
        compare(String(roots[0].excludedRelativePathPrefixes[0]), ".git");
        compare(String(roots[0].excludedRelativePathPrefixes[1]),
            "private/generated");
        compare(Boolean(argumentsList[2]), true);
        compare(Boolean(argumentsList[3]), true);
        compare(Boolean(argumentsList[4]), true);
        compare(Boolean(argumentsList[5]), true);

        window.destroy();
    }

    function test_filesystemDraftRejectsUnsafeExclusionsAndConflicts() {
        const window = createWindow({
            filesystemRoots: [{
                path: "/home/test/Documents",
                excludedRelativePathPrefixes: []
            }]
        });
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);
        compare(filesystem.draftRoots.length, 1);
        compare(filesystem.addExclusion(0, "../Secrets"), false);
        verify(filesystem.localOperationError.includes("parent-directory"));
        compare(filesystem.addExclusion(0, ".git"), true);
        compare(filesystem.draftDirty, true);

        page.searchFilesystemRoots = [{
            path: "/home/test/Downloads",
            excludedRelativePathPrefixes: []
        }];
        tryCompare(filesystem, "externalChangeWhileEditing", true);
        compare(filesystem.saveEnabled, false);
        compare(String(filesystem.draftRoots[0].path),
            "/home/test/Documents");
        filesystem.loadExternalState();
        compare(filesystem.externalChangeWhileEditing, false);
        compare(filesystem.draftDirty, false);
        compare(String(filesystem.draftRoots[0].path),
            "/home/test/Downloads");

        window.destroy();
    }

    function test_filesystemPickerPreservesExactDirectoryNames() {
        const window = createWindow();
        const filesystem = findChild(window.page, "searchdFilesystemSettings");
        verify(filesystem !== null);
        const path = filesystem.folderUrlToPath(
            "file:///home/test/Reports%20/%F0%9F%93%81%20");
        compare(path, "/home/test/Reports /\uD83D\uDCC1 ");
        verify(filesystem.addRootPath(path));
        compare(String(filesystem.draftRoots[0].path), path);
        verify(filesystem.addRootPath("/home/test/Reports /\uD83D\uDCC1"));
        compare(filesystem.addRootPath(
            "/home/test/Reports /./discard/../\uD83D\uDCC1 /"), false);
        compare(filesystem.draftRoots.length, 2);
        for (const url of ["https://example.org/folder", "file://host/folder",
                           "file:///home/test/%FF", "file:///home/test/%00"])
            compare(filesystem.folderUrlToPath(url), "");
        compare(searchFilesystemSpy.count, 0);
        window.destroy();
    }

    function test_filesystemPathValidationMatchesStoredLimits_data() {
        return [
            {tag: "unicode-control", value: "private\u0085folder", valid: false},
            {tag: "unpaired-high-surrogate", value: "private\uD800", valid: false},
            {tag: "unpaired-low-surrogate", value: "private\uDC00", valid: false},
            {tag: "unicode-limit", value: "\u00E9".repeat(16384), valid: true},
            {tag: "unicode-over-limit", value: "\u00E9".repeat(16385), valid: false},
            {tag: "supplementary-text", value: "\uD83D\uDCC1 ", valid: true}
        ];
    }

    function test_filesystemPathValidationMatchesStoredLimits(data) {
        const window = createWindow({
            filesystemRoots: [{path: "/home/test/Documents",
                               excludedRelativePathPrefixes: []}]
        });
        const filesystem = findChild(window.page, "searchdFilesystemSettings");
        compare(filesystem.validateExclusion(data.value).length === 0,
            data.valid);
        compare(filesystem.addExclusion(0, data.value), data.valid);
        compare(filesystem.draftRoots[0].excludedRelativePathPrefixes.length,
            data.valid ? 1 : 0);
        compare(searchFilesystemSpy.count, 0);
        window.destroy();
    }

    function test_filesystemDraftRejectsCanonicalDuplicatesAndCombinedOverflow() {
        const window = createWindow();
        const filesystem = findChild(window.page, "searchdFilesystemSettings");
        verify(filesystem.addRootPath("/home/test/Documents"));
        verify(filesystem.validateRoots([
            {path: "/home/test/Documents", excludedRelativePathPrefixes: []},
            {path: "/home/test/Other/../Documents/",
             excludedRelativePathPrefixes: []}
        ]).includes("only once"));
        verify(filesystem.validateRoots([
            {path: "/home/test/Documents",
             excludedRelativePathPrefixes: ["__proto__", "__proto__"]}
        ]).includes("only once"));
        verify(filesystem.addExclusion(0, "__proto__"));
        compare(filesystem.addExclusion(0, "__proto__"), false);
        verify(filesystem.addExclusion(0, "a".repeat(32768)));
        compare(filesystem.addExclusion(0, "b".repeat(32768)), false);
        verify(filesystem.localOperationError.includes("64 KiB"));
        compare(filesystem.draftRoots[0].excludedRelativePathPrefixes.length, 2);
        compare(filesystem.addRootPath("/home/test/\u0085"), false);
        compare(filesystem.addRootPath("/" + "c".repeat(65536)), false);
        compare(filesystem.draftRoots.length, 1);
        compare(searchFilesystemSpy.count, 0);
        window.destroy();
    }

    function test_filesystemAdvancedDefaultsArePrivateAndDoNotWrite() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);

        compare(filesystem.draftSearchTextAndMarkupContents, false);
        compare(filesystem.draftSearchSourceCodeContents, false);
        compare(filesystem.draftSearchDocumentContents, false);
        compare(filesystem.draftSearchDocumentProperties, false);
        compare(filesystem.draftSearchMediaMetadata, false);
        compare(filesystem.draftSearchEmbeddedGpsLocation, false);
        compare(filesystem.draftSearchUserExtendedAttributes, false);
        compare(filesystem.draftMaximumExtractedInputSizeMiB, 5);
        compare(filesystem.draftShowMatchedExcerpts, false);
        compare(filesystem.advancedDraftDirty, false);
        compare(filesystem.advancedDraftValid, true);
        compare(filesystem.advancedSaveEnabled, false);
        compare(searchFilesystemIndexingSpy.count, 0);
        compare(searchFilesystemSpy.count, 0);
        compare(resetSearchFilesystemSpy.count, 0);
        compare(findChild(page,
            "searchdFilesystemMetricValue-content-files").text, "0");
        compare(findChild(page,
            "searchdFilesystemMetricValue-metadata-files").text, "0");

        filesystem.draftSearchTextAndMarkupContents = true;
        filesystem.draftMaximumExtractedInputSizeMiB = 10;
        wait(0);
        compare(filesystem.advancedDraftDirty, true);
        compare(filesystem.advancedSaveEnabled, true);
        compare(searchFilesystemIndexingSpy.count, 0);
        compare(searchFilesystemSpy.count, 0);

        const privacyCopy = findChild(
            page, "searchdFilesystemContentPrivacyCopy"
        );
        verify(privacyCopy !== null);
        verify(privacyCopy.text.includes("off by default"));
        verify(privacyCopy.text.includes("private local SQLite index"));
        verify(privacyCopy.text.includes("CPU use"));
        verify(privacyCopy.text.includes("storage"));
        verify(privacyCopy.text.includes("no OCR"));

        window.destroy();
    }

    function test_filesystemAdvancedSaveUsesExactArgumentsAndAllowlists() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);

        const textToggle = findChild(
            page, "searchdFilesystemSearchTextAndMarkupContents"
        );
        const sourceToggle = findChild(
            page, "searchdFilesystemSearchSourceCodeContents"
        );
        const documentToggle = findChild(
            page, "searchdFilesystemSearchDocumentContents"
        );
        const propertiesToggle = findChild(
            page, "searchdFilesystemSearchDocumentProperties"
        );
        const mediaToggle = findChild(
            page, "searchdFilesystemSearchMediaMetadata"
        );
        const gpsToggle = findChild(
            page, "searchdFilesystemSearchEmbeddedGpsLocation"
        );
        const xattrToggle = findChild(
            page, "searchdFilesystemSearchUserExtendedAttributes"
        );
        const sizePicker = findChild(
            page, "searchdFilesystemMaximumExtractedInputSizeMiB"
        );
        const excerptToggle = findChild(
            page, "searchdFilesystemShowMatchedExcerpts"
        );
        const sourceAllowlist = findChild(
            page, "searchdFilesystemSourceCodeAllowlist"
        );
        const mediaAllowlist = findChild(
            page, "searchdFilesystemMediaMetadataAllowlist"
        );
        verify(textToggle !== null);
        verify(sourceToggle !== null);
        verify(documentToggle !== null);
        verify(propertiesToggle !== null);
        verify(mediaToggle !== null);
        verify(gpsToggle !== null);
        verify(xattrToggle !== null);
        verify(sizePicker !== null);
        verify(excerptToggle !== null);
        verify(sourceAllowlist !== null);
        verify(mediaAllowlist !== null);
        compare(sizePicker.count, 4);
        compare(sizePicker.textAt(0), "1 MiB per file");
        compare(sizePicker.textAt(1), "5 MiB per file");
        compare(sizePicker.textAt(2), "10 MiB per file");
        compare(sizePicker.textAt(3), "25 MiB per file");
        verify(sourceAllowlist.text.includes(".qml"));
        verify(sourceAllowlist.text.includes(".vhdl"));
        verify(!sourceAllowlist.text.includes(".toml"));
        verify(mediaAllowlist.text.includes(
            ".jpg, .jpeg, .tif, .tiff, .png, .webp"
        ));
        verify(mediaAllowlist.text.includes(
            ".mp3, .flac, .ogg, .oga, .opus, .m4a, .wav"
        ));
        verify(mediaAllowlist.text.includes(
            ".mp4, .m4v, .mov, .mkv, .webm"
        ));
        verify(mediaAllowlist.text.includes(
            "other media types stay name-only"
        ));

        filesystem.draftSearchTextAndMarkupContents = true;
        filesystem.draftSearchSourceCodeContents = true;
        filesystem.draftSearchDocumentContents = true;
        filesystem.draftSearchDocumentProperties = true;
        filesystem.draftSearchMediaMetadata = true;
        filesystem.draftSearchEmbeddedGpsLocation = true;
        filesystem.draftSearchUserExtendedAttributes = true;
        filesystem.draftMaximumExtractedInputSizeMiB = 25;
        filesystem.draftShowMatchedExcerpts = true;
        compare(filesystem.advancedDraftValid, true);
        filesystem.submitIndexingSave();

        compare(searchFilesystemIndexingSpy.count, 1);
        const argumentsList =
            searchFilesystemIndexingSpy.signalArguments[0];
        compare(Boolean(argumentsList[0]), true);
        compare(Boolean(argumentsList[1]), true);
        compare(Boolean(argumentsList[2]), true);
        compare(Boolean(argumentsList[3]), true);
        compare(Boolean(argumentsList[4]), true);
        compare(Boolean(argumentsList[5]), true);
        compare(Boolean(argumentsList[6]), true);
        compare(Number(argumentsList[7]), 25);
        compare(Boolean(argumentsList[8]), true);
        compare(searchFilesystemSpy.count, 0);

        window.destroy();
    }

    function test_filesystemExcerptDependencyBlocksInvalidDraft() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        const excerptToggle = findChild(
            page, "searchdFilesystemShowMatchedExcerpts"
        );
        const dependency = findChild(
            page, "searchdFilesystemExcerptDependency"
        );
        verify(filesystem !== null);
        verify(excerptToggle !== null);
        verify(dependency !== null);
        compare(excerptToggle.enabled, false);
        compare(dependency.visible, true);

        filesystem.draftShowMatchedExcerpts = true;
        compare(filesystem.advancedDraftValid, false);
        compare(filesystem.advancedSaveEnabled, false);
        verify(filesystem.advancedDraftIssue.includes(
            "at least one searchable content"
        ));
        compare(excerptToggle.enabled, true);
        filesystem.submitIndexingSave();
        compare(searchFilesystemIndexingSpy.count, 0);

        filesystem.draftSearchDocumentProperties = true;
        compare(filesystem.advancedDraftValid, true);
        compare(filesystem.advancedSaveEnabled, true);
        compare(excerptToggle.enabled, true);
        filesystem.draftMaximumExtractedInputSizeMiB = 2;
        compare(filesystem.advancedDraftValid, false);
        verify(filesystem.advancedDraftIssue.includes("1, 5, 10, or 25"));

        window.destroy();
    }

    function test_filesystemGpsRequiresMediaAndTurnsOffWithIt() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        const mediaToggle = findChild(
            page, "searchdFilesystemSearchMediaMetadata"
        );
        const gpsToggle = findChild(
            page, "searchdFilesystemSearchEmbeddedGpsLocation"
        );
        const gpsWarning = findChild(
            page, "searchdFilesystemGpsPrivacyWarning"
        );
        verify(filesystem !== null);
        verify(mediaToggle !== null);
        verify(gpsToggle !== null);
        verify(gpsWarning !== null);
        compare(mediaToggle.checked, false);
        compare(gpsToggle.checked, false);
        compare(gpsToggle.enabled, false);
        compare(gpsWarning.visible, false);

        filesystem.setMediaMetadataDraft(true);
        compare(filesystem.draftSearchMediaMetadata, true);
        compare(gpsToggle.enabled, true);
        filesystem.setEmbeddedGpsLocationDraft(true);
        compare(filesystem.draftSearchEmbeddedGpsLocation, true);
        compare(gpsWarning.visible, true);
        filesystem.setMediaMetadataDraft(false);
        compare(filesystem.draftSearchMediaMetadata, false);
        compare(filesystem.draftSearchEmbeddedGpsLocation, false);
        compare(gpsToggle.enabled, false);
        compare(gpsWarning.visible, false);

        filesystem.draftSearchEmbeddedGpsLocation = true;
        compare(filesystem.advancedDraftValid, false);
        verify(filesystem.advancedDraftIssue.includes(
            "requires media metadata"
        ));
        compare(filesystem.advancedSaveEnabled, false);
        filesystem.submitIndexingSave();
        compare(searchFilesystemIndexingSpy.count, 0);

        window.destroy();
    }

    function test_filesystemAdvancedExternalChangePreservesDraft() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);

        filesystem.draftSearchTextAndMarkupContents = true;
        compare(filesystem.advancedDraftDirty, true);
        window.filesystemSearchDocumentProperties = true;
        tryCompare(filesystem,
            "advancedExternalChangeWhileEditing", true);
        compare(filesystem.draftSearchTextAndMarkupContents, true);
        compare(filesystem.draftSearchDocumentProperties, false);
        compare(filesystem.advancedSaveEnabled, false);
        compare(findChild(page,
            "searchdFilesystemConflictBanner").visible, true);

        filesystem.keepDraftAgainstExternal();
        compare(filesystem.advancedExternalChangeWhileEditing, false);
        compare(filesystem.trustedSearchDocumentProperties, true);
        compare(filesystem.draftSearchDocumentProperties, false);
        compare(filesystem.advancedDraftDirty, true);
        compare(filesystem.advancedSaveEnabled, true);

        window.filesystemSearchSourceCodeContents = true;
        tryCompare(filesystem,
            "advancedExternalChangeWhileEditing", true);
        filesystem.loadExternalState();
        compare(filesystem.advancedExternalChangeWhileEditing, false);
        compare(filesystem.draftSearchTextAndMarkupContents, false);
        compare(filesystem.draftSearchSourceCodeContents, true);
        compare(filesystem.draftSearchDocumentProperties, true);
        compare(filesystem.advancedDraftDirty, false);
        compare(searchFilesystemIndexingSpy.count, 0);

        window.destroy();
    }

    function test_filesystemAdvancedUnavailableAndBusyBlockWrites() {
        const unavailableWindow = createWindow({
            settingsAvailable: false
        });
        let page = unavailableWindow.page;
        page.selectSection("files");
        let filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);
        filesystem.draftSearchTextAndMarkupContents = true;
        compare(filesystem.advancedControlsEnabled, false);
        compare(filesystem.advancedSaveEnabled, false);
        filesystem.submitIndexingSave();
        compare(searchFilesystemIndexingSpy.count, 0);
        unavailableWindow.destroy();

        const busyWindow = createWindow({settingsBusy: true});
        page = busyWindow.page;
        page.selectSection("files");
        filesystem = findChild(page, "searchdFilesystemSettings");
        verify(filesystem !== null);
        filesystem.draftSearchDocumentContents = true;
        compare(filesystem.advancedControlsEnabled, false);
        compare(filesystem.advancedSaveEnabled, false);
        compare(findChild(page,
            "searchdFilesystemSearchDocumentContents").enabled, false);
        filesystem.submitIndexingSave();
        compare(searchFilesystemIndexingSpy.count, 0);
        busyWindow.destroy();
    }

    function test_filesystemAdvancedSaveErrorPreservesDraft() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        const errorBanner = findChild(
            page, "searchdFilesystemErrorBanner"
        );
        verify(filesystem !== null);
        verify(errorBanner !== null);

        filesystem.draftSearchMediaMetadata = true;
        filesystem.draftMaximumExtractedInputSizeMiB = 10;
        filesystem.submitIndexingSave();
        compare(searchFilesystemIndexingSpy.count, 1);
        compare(filesystem.pendingAdvancedOperation, "save");

        window.settingsBusy = true;
        wait(0);
        window.filesystemIndexingOperationError =
            "The metadata policy could not be saved.";
        tryCompare(filesystem, "pendingAdvancedOperation", "");
        compare(filesystem.advancedLocalOperationError,
            "The metadata policy could not be saved.");
        compare(filesystem.draftSearchMediaMetadata, true);
        compare(filesystem.draftMaximumExtractedInputSizeMiB, 10);
        compare(filesystem.trustedSearchMediaMetadata, false);
        compare(filesystem.trustedMaximumExtractedInputSizeMiB, 5);
        compare(filesystem.advancedDraftDirty, true);
        compare(errorBanner.visible, true);

        window.settingsBusy = false;
        wait(0);
        compare(filesystem.advancedSaveEnabled, true);
        window.destroy();
    }

    function test_filesystemResetCoversBaselineAndAdvancedDefaults() {
        const window = createWindow({
            filesystemEnabled: true,
            filesystemRoots: [{
                path: "/home/test/Documents",
                excludedRelativePathPrefixes: ["private"]
            }],
            filesystemIncludeHidden: true,
            filesystemSearchTextAndMarkupContents: true,
            filesystemSearchDocumentProperties: true,
            filesystemSearchMediaMetadata: true,
            filesystemSearchEmbeddedGpsLocation: true,
            filesystemSearchUserExtendedAttributes: true,
            filesystemMaximumExtractedInputSizeMiB: 25,
            filesystemShowMatchedExcerpts: true
        });
        const page = window.page;
        page.selectSection("files");
        const filesystem = findChild(page, "searchdFilesystemSettings");
        const reset = findChild(page, "resetSearchdFilesystemButton");
        verify(filesystem !== null);
        verify(reset !== null);
        compare(filesystem.resetEnabled, true);
        verify(reset.Accessible.description.includes("clear every root"));
        verify(reset.Accessible.description.includes("5 MiB"));
        filesystem.submitReset();
        compare(resetSearchFilesystemSpy.count, 1);
        compare(searchFilesystemSpy.count, 0);
        compare(searchFilesystemIndexingSpy.count, 0);

        window.settingsBusy = true;
        window.filesystemEnabled = false;
        window.filesystemRoots = [];
        window.filesystemIncludeHidden = false;
        window.filesystemSearchTextAndMarkupContents = false;
        window.filesystemSearchDocumentProperties = false;
        window.filesystemSearchMediaMetadata = false;
        window.filesystemSearchEmbeddedGpsLocation = false;
        window.filesystemSearchUserExtendedAttributes = false;
        window.filesystemMaximumExtractedInputSizeMiB = 5;
        window.filesystemShowMatchedExcerpts = false;
        wait(0);
        window.settingsBusy = false;
        tryCompare(filesystem, "pendingOperation", "");
        tryCompare(filesystem, "pendingAdvancedOperation", "");
        compare(filesystem.draftEnabled, false);
        compare(filesystem.draftRoots.length, 0);
        compare(filesystem.draftIncludeHidden, false);
        compare(filesystem.draftSearchTextAndMarkupContents, false);
        compare(filesystem.draftSearchDocumentProperties, false);
        compare(filesystem.draftSearchMediaMetadata, false);
        compare(filesystem.draftSearchEmbeddedGpsLocation, false);
        compare(filesystem.draftSearchUserExtendedAttributes, false);
        compare(filesystem.draftMaximumExtractedInputSizeMiB, 5);
        compare(filesystem.draftShowMatchedExcerpts, false);
        compare(filesystem.draftDirty, false);
        compare(filesystem.advancedDraftDirty, false);
        compare(filesystem.resetEnabled, false);

        window.destroy();
    }

    function test_filesystemAdvancedCompactLayoutDoesNotOverflow() {
        const window = createWindow({
            width: 620,
            height: 480,
            filesystemSearchTextAndMarkupContents: true,
            filesystemMaximumExtractedInputSizeMiB: 10
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);
        const filesystem = findChild(page, "searchdFilesystemSettings");
        const contentCard = findChild(
            page, "searchdFilesystemContentCard"
        );
        const detailsCard = findChild(
            page, "searchdFilesystemDocumentDetailsCard"
        );
        const metadataCard = findChild(
            page, "searchdFilesystemMetadataCard"
        );
        const limitsCard = findChild(
            page, "searchdFilesystemExtractionLimitsCard"
        );
        const saveBar = findChild(page, "searchdFilesystemSaveBar");
        const sizePicker = findChild(
            page, "searchdFilesystemMaximumExtractedInputSizeMiB"
        );
        const indexingSave = findChild(
            page, "saveSearchdFilesystemIndexingButton"
        );
        verify(page.compact);
        verify(filesystem !== null);
        verify(contentCard !== null);
        verify(detailsCard !== null);
        verify(metadataCard !== null);
        verify(limitsCard !== null);
        verify(saveBar !== null);
        verify(sizePicker !== null);
        verify(indexingSave !== null);
        tryVerify(() => contentCard.width <= filesystem.width, 1000);
        verify(detailsCard.width <= filesystem.width);
        verify(metadataCard.width <= filesystem.width);
        verify(limitsCard.width <= filesystem.width);
        verify(saveBar.width <= filesystem.width);
        verify(sizePicker.width <= detailsCard.width);
        verify(sizePicker.implicitHeight >= 44);
        verify(indexingSave.implicitHeight >= 44);

        window.destroy();
    }

    function test_filesystemExtractorContractsAreVisibleAndExact() {
        const window = createWindow();
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const mediaFields = findChild(
            page, "searchdFilesystemMediaMetadataFieldAllowlist"
        );
        const mediaTypes = findChild(
            page, "searchdFilesystemMediaMetadataAllowlist"
        );
        const documentLimits = findChild(
            page, "searchdFilesystemDocumentExtractionLimits"
        );
        const mediaLimits = findChild(
            page, "searchdFilesystemMediaExtractionLimits"
        );
        const xattrLimits = findChild(
            page, "searchdFilesystemXattrExtractionLimits"
        );
        const sharedLimits = findChild(
            page, "searchdFilesystemSharedExtractionLimits"
        );
        verify(mediaFields !== null);
        verify(mediaTypes !== null);
        verify(documentLimits !== null);
        verify(mediaLimits !== null);
        verify(xattrLimits !== null);
        verify(sharedLimits !== null);
        compare(mediaFields.text,
            "Metadata field allowlist v1: title, subtitle, description, comment, creator, album-artist, album, composer, genre, date, copyright, keywords, camera-make, camera-model, and lens. Location fields, used only when Embedded GPS location is on: location-name, city, state, country, gps-latitude, gps-longitude, and gps-altitude.");
        compare(mediaTypes.text,
            "Media extension allowlist v1 — photo: .jpg, .jpeg, .tif, .tiff, .png, .webp; audio: .mp3, .flac, .ogg, .oga, .opus, .m4a, .wav; video: .mp4, .m4v, .mov, .mkv, .webm. Matching is case-insensitive; other media types stay name-only.");
        verify(documentLimits.text.includes("basename: 4,096 UTF-8 bytes"));
        verify(documentLimits.text.includes("extracted text: 1,048,576 code units"));
        verify(documentLimits.text.includes("PDF: 2,048 pages"));
        verify(documentLimits.text.includes("archive entry: 8 MiB"));
        verify(documentLimits.text.includes("expanded archive: 32 MiB"));
        verify(documentLimits.text.includes("4,096 total and 512 relevant"));
        compare(mediaLimits.text,
            "Media types and fields v1 — each metadata value: 4,096 code units; each descriptive or location aggregate: 32,768 code units.");
        verify(xattrLimits.text.includes("Textual user attributes v1"));
        verify(xattrLimits.text.includes("64 attributes"));
        verify(xattrLimits.text.includes("name list: 16 KiB"));
        verify(xattrLimits.text.includes("each name: 255 bytes"));
        verify(xattrLimits.text.includes("each value: 4 KiB"));
        verify(xattrLimits.text.includes("values read per file: 64 KiB"));
        verify(xattrLimits.text.includes("65,536 code units"));
        verify(sharedLimits.text.includes("2 seconds"));
        verify(sharedLimits.text.includes("supervised helpers"));
        verify(sharedLimits.text.includes("512 MiB of address space"));
        verify(sharedLimits.text.includes("240 code units"));
        verify(sharedLimits.text.includes("never persisted"));

        window.destroy();
    }

    function test_filesystemLifecycleStatesAreHonest_data() {
        return [
            {tag: "off", status: "off", title: "File search is off", results: false},
            {tag: "needs", status: "needs-folders", title: "Needs folders", results: false},
            {tag: "building", status: "building", title: "Building the first index", results: false},
            {tag: "ready", status: "ready", title: "Index ready", results: true},
            {tag: "updating", status: "updating", title: "Updating the index", results: true},
            {tag: "delayed", status: "changes-delayed", title: "Changes may be delayed", results: true},
            {tag: "partial", status: "partial", title: "Index partially available", results: true},
            {tag: "failed", status: "failed", title: "Indexing failed", results: true},
            {tag: "deleting", status: "deleting", title: "Deleting the stored index", results: false},
            {tag: "unavailable", status: "unavailable", title: "Index status unavailable", results: false}
        ];
    }

    function test_filesystemLifecycleStatesAreHonest(data) {
        const window = createWindow({
            filesystemRuntimeStatus: data.status,
            filesystemRuntimeGeneration: data.status === "off" ? 4 : 8,
            filesystemRuntimeResultsEnabled: data.results
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        const title = findChild(page, "searchdFilesystemStatusTitle");
        const detail = findChild(page, "searchdFilesystemStatusDetail");
        const badge = findChild(page, "searchdFilesystemStatusBadge");
        verify(card !== null);
        verify(title !== null);
        verify(detail !== null);
        verify(badge !== null);
        compare(title.text, data.title);
        compare(title.Accessible.role, Accessible.Heading);
        verify(detail.text.length > 20);
        if (data.status === "updating") {
            verify(detail.text.includes("remain searchable"));
            verify(detail.text.includes("replacement generation commits"));
        }
        if (data.status === "partial") {
            verify(detail.text.includes("later filesystem changes may be delayed"));
            verify(detail.text.includes("a rescan catches later changes"));
        }
        compare(card.normalizedStatus, data.status);
        compare(badge.text, data.results
            ? "Results enabled" : "Results withheld");

        window.destroy();
    }

    function test_filesystemExtractionDiagnosticsUseExactBoundedTail() {
        const skipped = [
            {code: "invalid-roots", count: 0},
            {code: "duplicate-roots", count: 0},
            {code: "unsupported-filesystem-roots", count: 0},
            {code: "hidden-entries", count: 0},
            {code: "symbolic-links", count: 0},
            {code: "rejected-symlink-targets", count: 0},
            {code: "mount-boundaries", count: 0},
            {code: "unsupported-filesystem-entries", count: 0},
            {code: "special-entries", count: 0},
            {code: "invalid-names", count: 0},
            {code: "invalid-attributes", count: 0},
            {code: "excluded-entries", count: 0},
            {code: "over-depth-limit", count: 0},
            {code: "over-path-limit", count: 0},
            {code: "access-failures", count: 0},
            {code: "loops", count: 0},
            {code: "duplicate-directory-targets", count: 0},
            {code: "entry-limit", count: 0},
            {code: "extraction-unsupported-types", count: 8},
            {code: "extraction-source-disabled", count: 7},
            {code: "extraction-size-limit-exceeded", count: 6},
            {code: "extraction-encrypted-documents", count: 5},
            {code: "extraction-changed-files", count: 4},
            {code: "extraction-resource-limits", count: 3},
            {code: "extraction-failures", count: 2}
        ];
        const window = createWindow({
            filesystemRuntimeStatus: "partial",
            filesystemRuntimeSkippedCounts: skipped
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        verify(card !== null);
        compare(card.nonzeroSkippedCount, 7);
        compare(card.skippedDiagnostics.length, 6);
        compare(card.skippedDiagnosticsTruncated, true);
        compare(card.skippedDiagnostics[0].label,
            "Unsupported extraction file types");
        verify(findChild(page,
            "searchdFilesystemSkipped-extraction-resource-limits") !== null);
        compare(findChild(page,
            "searchdFilesystemSkipped-extraction-failures"), null);

        window.destroy();
    }

    function test_filesystemMetadataDiagnosticsUseExactBoundedTail() {
        const skipped = [
            {code: "invalid-roots", count: 0},
            {code: "duplicate-roots", count: 0},
            {code: "unsupported-filesystem-roots", count: 0},
            {code: "hidden-entries", count: 0},
            {code: "symbolic-links", count: 0},
            {code: "rejected-symlink-targets", count: 0},
            {code: "mount-boundaries", count: 0},
            {code: "unsupported-filesystem-entries", count: 0},
            {code: "special-entries", count: 0},
            {code: "invalid-names", count: 0},
            {code: "invalid-attributes", count: 0},
            {code: "excluded-entries", count: 0},
            {code: "over-depth-limit", count: 0},
            {code: "over-path-limit", count: 0},
            {code: "access-failures", count: 0},
            {code: "loops", count: 0},
            {code: "duplicate-directory-targets", count: 0},
            {code: "entry-limit", count: 0},
            {code: "extraction-unsupported-types", count: 0},
            {code: "extraction-source-disabled", count: 0},
            {code: "extraction-size-limit-exceeded", count: 0},
            {code: "extraction-encrypted-documents", count: 0},
            {code: "extraction-changed-files", count: 0},
            {code: "extraction-resource-limits", count: 0},
            {code: "extraction-failures", count: 0},
            {code: "extraction-time-budget-exceeded", count: 12},
            {code: "media-unsupported-types", count: 11},
            {code: "media-size-limit-exceeded", count: 10},
            {code: "media-time-budget-exceeded", count: 9},
            {code: "media-resource-limits", count: 8},
            {code: "media-failures", count: 7},
            {code: "xattr-unsupported-filesystems", count: 6},
            {code: "xattr-access-failures", count: 5},
            {code: "xattr-invalid-text-values", count: 4},
            {code: "xattr-resource-limits", count: 3},
            {code: "xattr-time-budget-exceeded", count: 2},
            {code: "xattr-failures", count: 1},
            {code: "must-not-be-read-past-contract-bound", count: 99}
        ];
        const window = createWindow({
            filesystemRuntimeStatus: "partial",
            filesystemRuntimeSkippedCounts: skipped
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        verify(card !== null);
        compare(card.nonzeroSkippedCount, 12);
        compare(card.skippedDiagnostics.length, 6);
        compare(card.skippedDiagnosticsTruncated, true);
        compare(card.skippedDiagnostics[0].label, "Extraction time limit");
        compare(card.skippedDiagnostics[1].label,
            "Unsupported media file types");
        compare(card.skippedDiagnostics[5].label,
            "Media metadata failures");
        compare(card.skippedLabel("xattr-unsupported-filesystems"),
            "Filesystems without user attributes");
        compare(card.skippedLabel("xattr-access-failures"),
            "Extended-attribute access failures");
        compare(card.skippedLabel("xattr-invalid-text-values"),
            "Invalid textual extended attributes");
        compare(card.skippedLabel("xattr-resource-limits"),
            "Extended-attribute resource limits");
        compare(card.skippedLabel("xattr-time-budget-exceeded"),
            "Extended-attribute time limit");
        compare(card.skippedLabel("xattr-failures"),
            "Extended-attribute failures");
        compare(findChild(page,
            "searchdFilesystemSkipped-must-not-be-read-past-contract-bound"),
            null);

        window.destroy();
    }

    function test_filesystemAggregateMetricsAndRootHealthUseAuthorityPaths() {
        const window = createWindow({
            filesystemEnabled: true,
            filesystemRoots: [
                {
                    path: "/home/test/Documents",
                    excludedRelativePathPrefixes: []
                },
                {
                    path: "/home/test/Photos",
                    excludedRelativePathPrefixes: []
                }
            ],
            filesystemRuntimeStatus: "partial",
            filesystemRuntimeIndexedFiles: 80,
            filesystemRuntimeIndexedFolders: 12,
            filesystemRuntimeIndexedContentFiles: 23,
            filesystemRuntimeIndexedMetadataFiles: 17,
            filesystemRuntimeRootHealth: [
                {
                    configuredRootIndex: 1,
                    status: "watch-unavailable",
                    indexedFiles: 30,
                    indexedFolders: 4,
                    watchedDirectories: 0,
                    path: "/untrusted/spoofed-path"
                },
                {
                    configuredRootIndex: 0,
                    status: "ready",
                    indexedFiles: 50,
                    indexedFolders: 8,
                    watchedDirectories: 8
                },
                {
                    configuredRootIndex: 0,
                    status: "resource-limit",
                    indexedFiles: 999,
                    indexedFolders: 999,
                    watchedDirectories: 999
                },
                {
                    configuredRootIndex: 99,
                    status: "ready",
                    indexedFiles: 1,
                    indexedFolders: 1,
                    watchedDirectories: 1
                },
                {
                    configuredRootIndex: 1,
                    status: "invented-status",
                    indexedFiles: 1,
                    indexedFolders: 1,
                    watchedDirectories: 1
                }
            ]
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        verify(card !== null);
        compare(findChild(page,
            "searchdFilesystemMetricValue-content-files").text, "23");
        compare(findChild(page,
            "searchdFilesystemMetricValue-metadata-files").text, "17");
        compare(card.rootHealthDiagnostics.length, 2);
        compare(card.rootHealthDiagnostics[0].configuredRootIndex, 1);
        compare(card.rootHealthDiagnostics[0].path, "/home/test/Photos");
        compare(card.rootHealthDiagnostics[0].status, "watch-unavailable");
        compare(card.rootHealthDiagnostics[1].configuredRootIndex, 0);
        compare(card.rootHealthDiagnostics[1].path, "/home/test/Documents");
        const photosPath = findChild(
            page, "searchdFilesystemRootHealthPath-1"
        );
        const photosStatus = findChild(
            page, "searchdFilesystemRootHealthStatus-1"
        );
        verify(photosPath !== null);
        verify(photosStatus !== null);
        verify(photosPath.text.includes("/home/test/Photos"));
        verify(!photosPath.text.includes("spoofed"));
        compare(photosStatus.text, "Watch unavailable");
        compare(card.rootHealthStatusLabel("partial"), "Partially indexed");
        compare(card.rootHealthStatusLabel("invalid-root"), "Invalid folder");
        compare(card.rootHealthStatusLabel("duplicate-root"),
            "Duplicate folder");
        compare(card.rootHealthStatusLabel("unsupported-filesystem"),
            "Unsupported filesystem");
        compare(card.rootHealthStatusLabel("resource-limit"),
            "Resource limit reached");
        compare(card.rootHealthStatusAccepted("invented-status"), false);
        verify(findChild(page, "searchdFilesystemRootHealth-99") === null);

        window.destroy();
    }

    function test_filesystemRootHealthWaitsForExactSavedRevision() {
        const documents = {path: "/home/test/Documents",
                           excludedRelativePathPrefixes: []};
        const photos = {path: "/home/test/Photos",
                        excludedRelativePathPrefixes: []};
        const window = createWindow({
            filesystemEnabled: true,
            filesystemRoots: [documents, photos],
            searchConfigurationRevisionToken: "9007199254740992",
            filesystemRuntimeConfigRevision: "9007199254740992",
            filesystemRuntimeStatus: "ready",
            filesystemRuntimeGeneration: 3,
            filesystemRuntimeIndexedFiles: 12,
            filesystemRuntimeRootHealth: [
                {configuredRootIndex: 0, status: "ready", indexedFiles: 8,
                 indexedFolders: 2, watchedDirectories: 2},
                {configuredRootIndex: 1, status: "partial", indexedFiles: 4,
                 indexedFolders: 1, watchedDirectories: 1}
            ]
        });
        const page = window.page;
        page.selectSection("files");
        const card = findChild(page, "searchdFilesystemLifecycleCard");
        compare(card.rootHealthDiagnostics.length, 2);
        compare(card.rootHealthDiagnostics[0].path, documents.path);

        window.searchConfigurationRevisionToken = "9007199254740993";
        window.filesystemRoots = [photos, documents];
        tryCompare(card, "rootHealthConfigurationCurrent", false);
        compare(card.rootHealthDiagnostics.length, 0);
        verify(findChild(page, "searchdFilesystemNoRootHealth").text
            .includes("Awaiting updated folder health"));
        compare(card.indexedFiles, 12);
        compare(card.rescanAvailable, true);
        compare(card.deleteAvailable, true);

        window.filesystemRuntimeConfigRevision = "9007199254740993";
        tryCompare(card, "rootHealthConfigurationCurrent", true);
        compare(card.rootHealthDiagnostics.length, 2);
        compare(card.rootHealthDiagnostics[0].path, photos.path);
        compare(card.rootHealthDiagnostics[1].path, documents.path);
        window.settingsAvailable = false;
        tryCompare(card, "rootHealthConfigurationCurrent", false);
        compare(card.rootHealthDiagnostics.length, 0);
        compare(card.deleteAvailable, true);
        window.destroy();
    }

    function test_historicalSuccessAloneIsNotStoredIndexEvidence() {
        const window = createWindow({
            filesystemRuntimeStatus: "off",
            filesystemRuntimeGeneration: 0,
            filesystemRuntimeIndexedFiles: 0,
            filesystemRuntimeIndexedFolders: 0,
            filesystemRuntimeIndexSizeBytes: 0,
            filesystemRuntimeLastSuccessMilliseconds: 1767225600000
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        const remove = findChild(page,
            "deleteSearchdFilesystemIndexButton");
        verify(card !== null);
        compare(card.hasStoredIndex, false);
        compare(remove.enabled, false);

        window.destroy();
    }

    function test_offStatusRetainsDeleteForStoredIndexBytes() {
        const window = createWindow({
            filesystemRuntimeStatus: "off",
            filesystemRuntimeGeneration: 0,
            filesystemRuntimeIndexedFiles: 0,
            filesystemRuntimeIndexedFolders: 0,
            filesystemRuntimeIndexSizeBytes: 1048576,
            filesystemRuntimeResultsEnabled: false
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        const remove = findChild(page,
            "deleteSearchdFilesystemIndexButton");
        verify(card !== null);
        compare(card.hasStoredIndex, true);
        compare(card.deleteAvailable, true);
        compare(remove.visible, true);
        compare(remove.enabled, true);

        window.destroy();
    }

    function test_filesystemMetricsDiagnosticsAndMaintenanceAreBounded() {
        const skipped = [
            {code: "hidden-entries", count: 18},
            {code: "symbolic-links", count: 4},
            {code: "mount-boundaries", count: 3},
            {code: "excluded-entries", count: 21},
            {code: "access-failures", count: 2},
            {code: "loops", count: 1},
            {code: "entry-limit", count: 7},
            {code: "invalid-names", count: 0}
        ];
        const window = createWindow({
            filesystemEnabled: true,
            filesystemRoots: [{
                path: "/home/test/Documents",
                excludedRelativePathPrefixes: []
            }],
            filesystemRuntimeStatus: "partial",
            filesystemRuntimeErrorCode: "resource-limit-reached",
            filesystemRuntimeConfigRevision: "42",
            filesystemRuntimeGeneration: "17",
            filesystemRuntimeIndexedFiles: 1250,
            filesystemRuntimeIndexedFolders: 84,
            filesystemRuntimeIndexSizeBytes: 2097152,
            filesystemRuntimeLastSuccessMilliseconds: 1767225600000,
            filesystemRuntimeSkippedCounts: skipped,
            filesystemRuntimeResultsEnabled: true,
            filesystemMaintenanceAction: "rescan",
            filesystemMaintenanceStatus: "accepted"
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const card = findChild(page, "searchdFilesystemLifecycleCard");
        verify(card !== null);
        compare(card.skippedDiagnostics.length, 6);
        compare(card.nonzeroSkippedCount, 7);
        compare(card.skippedDiagnosticsTruncated, true);
        compare(findChild(page, "searchdFilesystemGeneration").text,
            "Index generation  17");
        compare(findChild(page, "searchdFilesystemConfigRevision").text,
            "Configuration revision  42");
        compare(findChild(page, "searchdFilesystemMetricValue-size").text,
            "2.0 MiB");
        compare(findChild(page,
            "searchdFilesystemSkipped-hidden-entries") !== null, true);
        compare(findChild(page,
            "searchdFilesystemSkipped-entry-limit"), null);
        compare(findChild(page,
            "searchdFilesystemSkippedTruncated").visible, true);
        const error = findChild(page, "searchdFilesystemLifecycleError");
        verify(error.visible);
        verify(error.text.includes("resource-limit-reached"));
        compare(error.Accessible.role, Accessible.AlertMessage);
        const maintenance = findChild(page,
            "searchdFilesystemMaintenanceMessage");
        verify(maintenance.visible);
        compare(findChild(page,
            "searchdFilesystemMaintenanceTitle").text,
            "Rescan accepted");

        window.destroy();
    }

    function test_filesystemRetryRescanAndDeleteRequireSafeStates() {
        const window = createWindow({
            filesystemEnabled: true,
            filesystemRoots: [{
                path: "/home/test/Documents",
                excludedRelativePathPrefixes: []
            }],
            filesystemRuntimeStatus: "ready",
            filesystemRuntimeGeneration: 9,
            filesystemRuntimeIndexedFiles: 320,
            filesystemRuntimeIndexSizeBytes: 1048576,
            filesystemRuntimeResultsEnabled: true
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const lifecycle = findChild(page,
            "searchdFilesystemLifecycleCard");
        const rescan = findChild(page,
            "rescanSearchdFilesystemIndexButton");
        const remove = findChild(page,
            "deleteSearchdFilesystemIndexButton");
        verify(lifecycle !== null);
        verify(rescan.visible);
        verify(rescan.enabled);
        verify(rescan.implicitHeight >= 44);
        verify(remove.enabled);
        verify(remove.implicitHeight >= 44);
        clickItem(rescan);
        compare(rescanSearchFilesystemIndexSpy.count, 1);

        lifecycle.requestDeleteConfirmation();
        const dialog = findChild(page, "searchdFilesystemDeleteDialog");
        const cancel = findChild(page,
            "cancelSearchdFilesystemIndexDeletionButton");
        const confirm = findChild(page,
            "confirmSearchdFilesystemIndexDeletionButton");
        const warning = findChild(page,
            "searchdFilesystemDeleteWarning");
        const forensic = findChild(page,
            "searchdFilesystemDeleteForensicCopy");
        const restartNotice = findChild(page,
            "searchdFilesystemDeleteRestartNotice");
        verify(dialog !== null);
        tryCompare(dialog, "opened", true);
        tryCompare(cancel, "activeFocus", true);
        verify(cancel.implicitHeight >= 44);
        verify(confirm.implicitHeight >= 44);
        verify(warning.text.includes("SQLite"));
        verify(warning.text.includes("WAL"));
        verify(warning.text.includes("SHM"));
        verify(warning.text.includes("does not delete any source"));
        verify(forensic.text.includes("not forensic erasure"));
        verify(restartNotice.text.includes("only after Retry"));
        verify(restartNotice.text.includes("saved indexing-configuration"));

        keyClick(Qt.Key_Escape);
        tryCompare(dialog, "opened", false);
        compare(deleteSearchFilesystemIndexSpy.count, 0);

        lifecycle.requestDeleteConfirmation();
        tryCompare(dialog, "opened", true);
        clickItem(confirm);
        compare(deleteSearchFilesystemIndexSpy.count, 1);
        compare(dialog.opened, false);
        confirm.clicked();
        compare(deleteSearchFilesystemIndexSpy.count, 1);

        window.filesystemRuntimeStatus = "failed";
        window.filesystemRuntimeErrorCode = "index-deleted";
        wait(0);
        const retry = findChild(page,
            "retrySearchdFilesystemIndexButton");
        const deletedError = findChild(page,
            "searchdFilesystemLifecycleError");
        verify(retry.visible);
        verify(retry.enabled);
        verify(deletedError.text.includes("Choose Retry"));
        clickItem(retry);
        compare(retrySearchFilesystemIndexSpy.count, 1);

        window.destroy();
    }

    function test_filesystemRebuildIsDistinctAndStateAware() {
        const window = createWindow({
            filesystemEnabled: true,
            filesystemRoots: [{
                path: "/home/test/Documents",
                excludedRelativePathPrefixes: []
            }],
            filesystemRuntimeStatus: "ready",
            filesystemRuntimeGeneration: 9,
            filesystemRuntimeIndexedFiles: 320,
            filesystemRuntimeResultsEnabled: true
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);

        const rebuild = findChild(page,
            "rebuildSearchdFilesystemIndexButton");
        const maintenanceTitle = findChild(page,
            "searchdFilesystemMaintenanceTitle");
        verify(rebuild !== null);
        verify(maintenanceTitle !== null);
        compare(rebuild.text, "Rebuild index");
        verify(rebuild.enabled);
        verify(rebuild.implicitHeight >= 44);
        verify(rebuild.Accessible.description.includes(
            "every supported field"
        ));
        verify(rebuild.Accessible.description.includes(
            "fresh replacement generation"
        ));
        clickItem(rebuild);
        compare(rebuildSearchFilesystemIndexSpy.count, 1);
        compare(rescanSearchFilesystemIndexSpy.count, 0);
        compare(retrySearchFilesystemIndexSpy.count, 0);
        compare(deleteSearchFilesystemIndexSpy.count, 0);

        window.filesystemMaintenanceAction = "rebuild";
        window.filesystemMaintenancePending = true;
        wait(0);
        compare(rebuild.text, "Rebuilding…");
        compare(rebuild.enabled, false);
        compare(maintenanceTitle.text, "Requesting a rebuild…");

        window.filesystemMaintenancePending = false;
        window.filesystemMaintenanceStatus = "accepted";
        wait(0);
        compare(maintenanceTitle.text, "Rebuild accepted");

        window.filesystemMaintenanceStatus = "idle";
        window.filesystemMaintenanceAction = "";
        window.filesystemRuntimeStatus = "building";
        wait(0);
        compare(rebuild.enabled, false);
        clickItem(rebuild);
        compare(rebuildSearchFilesystemIndexSpy.count, 1);

        window.filesystemRuntimeStatus = "failed";
        wait(0);
        compare(rebuild.enabled, true);
        window.destroy();
    }

    function test_filesystemLifecycleCompactRtlAndReducedMotion() {
        const window = createWindow({
            width: 620,
            height: 480,
            filesystemEnabled: true,
            filesystemRoots: [{
                path: "/home/test/Documents",
                excludedRelativePathPrefixes: []
            }],
            filesystemRuntimeStatus: "building",
            filesystemRuntimeGeneration: 0,
            pageAnimationsEnabled: false,
            pageDirection: Qt.RightToLeft
        });
        const page = window.page;
        page.selectSection("files");
        wait(0);
        const filesystem = findChild(page, "searchdFilesystemSettings");
        const card = findChild(page, "searchdFilesystemLifecycleCard");
        const pulse = findChild(page,
            "searchdFilesystemPulseAnimation");
        const rescan = findChild(page,
            "rescanSearchdFilesystemIndexButton");
        const remove = findChild(page,
            "deleteSearchdFilesystemIndexButton");
        const rebuild = findChild(page,
            "rebuildSearchdFilesystemIndexButton");
        verify(page.compact);
        compare(page.layoutDirection, Qt.RightToLeft);
        tryVerify(() => card.width <= page.width, 1000,
            "Lifecycle card %1, filesystem %2, parent %3, page %4"
                .arg(card.width).arg(filesystem.width)
                .arg(filesystem.parent.width).arg(page.width));
        verify(pulse !== null);
        compare(pulse.running, false);
        verify(rescan.implicitHeight >= 44);
        verify(remove.implicitHeight >= 44);
        verify(rebuild.implicitHeight >= 44);
        compare(rebuild.enabled, false);
        verify(rescan.Accessible.name.length > 0);
        verify(remove.Accessible.description.includes("confirmation"));

        window.destroy();
    }

    function test_filteredResultNeverMarksPinnedAppsMissing() {
        const window = createWindow();
        const page = window.page;
        page.active = true;
        window.authorityFavorites = ["org.example.Terminal.desktop"];
        page.catalogFilterText = "editor";
        window.catalogApplications = [testCase.applications[1]];
        page.catalogGeneration = 8;
        tryVerify(() => !!page.applicationCache["org.example.Editor.desktop"]);
        compare(page.fullCatalogObserved, false);
        compare(page.missingFavoriteCount, 0);

        // The controller retires the filtered catalog before clearing text.
        page.active = false;
        page.catalogStatus = "initializing";
        window.catalogApplications = [];
        page.catalogFilterText = "";
        wait(0);
        compare(page.fullCatalogObserved, false);
        compare(page.missingFavoriteCount, 0);

        page.catalogSession = "dock";
        page.queryPending = true;
        wait(0);
        compare(page.fullCatalogObserved, false);
        compare(page.missingFavoriteCount, 0);
        window.catalogApplications = testCase.applications;
        page.catalogStatus = "ready";
        page.queryPending = false;
        tryCompare(page, "fullCatalogObserved", true);
        compare(page.missingFavoriteCount, 0);
        verify(!!page.applicationCache["org.example.Terminal.desktop"]);
        window.destroy();
    }

    function test_filterAndSessionSignalsAreBoundToActiveLifetime() {
        const window = createWindow();
        const page = window.page;

        page.active = true;
        compare(beginSpy.count, 1);
        page.active = true;
        compare(beginSpy.count, 1);

        const filter = findChild(page, "launcherApplicationFilter");
        verify(filter !== null);
        filter.forceActiveFocus();
        keyClick(Qt.Key_E);
        keyClick(Qt.Key_D);
        keyClick(Qt.Key_I);
        keyClick(Qt.Key_T);
        verify(filterSpy.count > 0);
        compare(
            String(filterSpy.signalArguments[filterSpy.count - 1][0]),
            "edit"
        );

        page.active = false;
        compare(endSpy.count, 1);
        page.active = false;
        compare(endSpy.count, 1);

        page.catalogSession = "dock";
        compare(beginSpy.count, 2);
        page.catalogSession = "launcher";
        compare(beginSpy.count, 3);
        page.catalogSession = "";
        compare(endSpy.count, 2);
        window.destroy();
    }
}
