import QtQuick
import QtTest
import "../../src/settings" as Settings

TestCase {
    name: "SettingsRoutes"

    Component {
        id: mainComponent

        Settings.Main {
            visible: false
        }
    }

    function createRoute(destination, anchor) {
        const application = createTemporaryObject(mainComponent, this, {
            startupRouteRequested: true,
            startupRouteDestination: destination,
            startupRouteAnchor: anchor
        });
        verify(application !== null);
        compare(application.startupRouteApplied, true);
        wait(0);
        return application;
    }

    function verifyRoute(application, expected) {
        compare(application.currentPage, expected.page);
        if (expected.hyprlandSection !== undefined)
            compare(application.hyprlandSection, expected.hyprlandSection);

        if (expected.searchdSection !== undefined) {
            compare(application.launcherSettingsPage.currentSection,
                    expected.searchdSection);
        }
        const appearance = findChild(application, "appearancePage");
        const input = findChild(application, "inputPage");
        const windows = findChild(application, "windowsLayoutPage");
        const workspaces = findChild(application, "workspacesPage");
        const bindings = findChild(application, "bindingsPage");
        const rules = findChild(application, "rulesPage");
        const catalog = findChild(application, "hyprlandCatalogPage");

        if (expected.appearanceTab !== undefined) {
            verify(appearance !== null);
            compare(appearance.appearanceTabIndex, expected.appearanceTab);
        }
        if (expected.inputTab !== undefined) {
            verify(input !== null);
            compare(input.inputTabIndex, expected.inputTab);
        }
        if (expected.windowsTab !== undefined) {
            verify(windows !== null);
            compare(windows.engineTabIndex, expected.windowsTab);
        }
        if (expected.workspacesTab !== undefined) {
            verify(workspaces !== null);
            compare(workspaces.workspacesTabIndex, expected.workspacesTab);
        }
        if (expected.bindingsTab !== undefined) {
            verify(bindings !== null);
            compare(bindings.currentTab, expected.bindingsTab);
        }
        if (expected.rulesTab !== undefined) {
            verify(rules !== null);
            compare(rules.rulesTabIndex, expected.rulesTab);
        }
        if (expected.catalogCategory !== undefined) {
            verify(catalog !== null);
            compare(application.hyprlandCategory, expected.catalogCategory);
            compare(catalog.selectedModule, expected.catalogModule);
        }
    }

    function test_topLevelDestinations_data() {
        return [
            {tag: "bar", destination: "bar", page: "bar"},
            {tag: "dock", destination: "dock", page: "dock"},
            {tag: "frame", destination: "frame", page: "frame"},
            {tag: "power", destination: "power", page: "power"},
            {tag: "authentication", destination: "authentication", page: "authentication"},
            {tag: "screen-sharing", destination: "screen-sharing", page: "screen-sharing"},
            {tag: "network", destination: "network", page: "network"},
            {tag: "audio", destination: "audio", page: "audio"},
            {tag: "time", destination: "time", page: "time"},
            {tag: "lock-login", destination: "lock-login", page: "lock-login"},
            {tag: "online-accounts", destination: "online-accounts", page: "online-accounts"},
            {tag: "home", destination: "home", page: "home"},
            {tag: "searchd", destination: "searchd", page: "launcher"},
            {tag: "appearance", destination: "appearance", page: "appearance"},
            {tag: "wallpaper", destination: "wallpaper", page: "wallpaper"},
            {tag: "input", destination: "input", page: "input"},
            {tag: "displays", destination: "displays", page: "displays"},
            {tag: "windows", destination: "windows", page: "windows"},
            {tag: "workspaces", destination: "workspaces", page: "workspaces"},
            {tag: "bindings", destination: "bindings", page: "hyprland", hyprlandSection: "bindings"},
            {tag: "rules", destination: "rules", page: "rules"},
            {tag: "advanced", destination: "advanced", page: "advanced"},
            {tag: "components", destination: "components", page: "components"},
            {tag: "hyprland-overview", destination: "hyprland-overview", page: "hyprland", hyprlandSection: "overview"},
            {tag: "input-devices", destination: "input-devices", page: "hyprland", hyprlandSection: "devices"},
            {tag: "environment", destination: "environment", page: "hyprland", hyprlandSection: "environment"},
            {tag: "permissions", destination: "permissions", page: "hyprland", hyprlandSection: "permissions"}
        ];
    }

    function test_topLevelDestinations(data) {
        const application = createRoute(data.destination, "");
        verifyRoute(application, data);
        if (data.destination === "screen-sharing" || data.destination === "authentication") {
            const pageName = data.destination === "authentication" ? "authenticationPage" : "screenSharingPage";
            compare(application.navigationItem(data.page).checked, true);
            compare(findChild(application, pageName), null);
            application.visible = true;
            tryVerify(() => findChild(application, pageName) !== null);
            const page = findChild(application, pageName);
            verify(page.visible);
            if (data.destination === "screen-sharing")
                verify(!page.portal.busy);
            else
                verify(page.readiness !== null);
            application.currentPage = "bar";
            tryVerify(() => findChild(application, pageName) === null);
        }
        if (data.destination === "frame" || data.destination === "dock") {
            const page = findChild(application, data.page + "SettingsPage");
            verify(page !== null);
            compare(page.framePage, data.destination === "frame");
            compare(application.navigationItem(data.page).checked, true);
        }
        if (data.destination === "time") {
            const page = findChild(application, "timePage");
            verify(page !== null);
            for (const name of ["timeHourCycleSelector", "timeLocaleSelector",
                                "timeLeadingZeroSelector", "timeShowPeriodSelector",
                                "timeWidgetShowSeconds"])
                verify(findChild(page, name) !== null, name);
            compare(findChild(application, "timeWidgetSettingsCard"), null);
            compare(findChild(application, "timeOpenWidgetSettings"), null);
            compare(findChild(application, "timeWidgetOpenTime"), null);
        }
    }

    function test_anchoredDestinations_data() {
        return [
            {tag: "searchd-experience", destination: "searchd", anchor: "experience", page: "launcher", searchdSection: "experience"},
            {tag: "searchd-open-full", destination: "searchd", anchor: "open-full-launcher", page: "launcher", searchdSection: "experience"},
            {tag: "searchd-open-bar", destination: "searchd", anchor: "open-search-bar", page: "launcher", searchdSection: "experience"},
            {tag: "searchd-applications", destination: "searchd", anchor: "applications", page: "launcher", searchdSection: "applications"},
            {tag: "searchd-files", destination: "searchd", anchor: "files-and-folders", page: "launcher", searchdSection: "files"},
            {tag: "searchd-web", destination: "searchd", anchor: "web", page: "launcher", searchdSection: "web"},
            {tag: "appearance-visuals", destination: "appearance", anchor: "visuals", page: "appearance", appearanceTab: 0},
            {tag: "appearance-animations", destination: "appearance", anchor: "animations", page: "appearance", appearanceTab: 1},
            {tag: "input-global", destination: "input", anchor: "global", page: "input", inputTab: 0},
            {tag: "input-devices", destination: "input", anchor: "devices", page: "input", inputTab: 1},
            {tag: "input-gestures", destination: "input", anchor: "gestures", page: "input", inputTab: 2},
            {tag: "windows-dwindle", destination: "windows", anchor: "dwindle", page: "windows", windowsTab: 0},
            {tag: "windows-master", destination: "windows", anchor: "master", page: "windows", windowsTab: 1},
            {tag: "windows-scrolling", destination: "windows", anchor: "scrolling", page: "windows", windowsTab: 2},
            {tag: "workspaces-behavior", destination: "workspaces", anchor: "behavior", page: "workspaces", workspacesTab: 0},
            {tag: "workspace-rules", destination: "workspaces", anchor: "workspace-rules", page: "workspaces", workspacesTab: 1},
            {tag: "bindings-shortcuts", destination: "bindings", anchor: "shortcuts", page: "hyprland", hyprlandSection: "bindings", bindingsTab: 0},
            {tag: "bindings-submaps", destination: "bindings", anchor: "submaps", page: "hyprland", hyprlandSection: "bindings", bindingsTab: 1},
            {tag: "rules-window", destination: "rules", anchor: "window-rules", page: "rules", rulesTab: 0},
            {tag: "rules-layer", destination: "rules", anchor: "layer-rules", page: "rules", rulesTab: 1},
            {tag: "catalog-appearance", destination: "hyprland-catalog", anchor: "catalog-appearance", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "appearance", catalogModule: ""},
            {tag: "catalog-appearance-animations", destination: "hyprland-catalog", anchor: "catalog-appearance-animations", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "appearance", catalogModule: "animations"},
            {tag: "catalog-appearance-decoration", destination: "hyprland-catalog", anchor: "catalog-appearance-decoration", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "appearance", catalogModule: "decoration"},
            {tag: "catalog-appearance-cursor", destination: "hyprland-catalog", anchor: "catalog-appearance-cursor", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "appearance", catalogModule: "cursor"},
            {tag: "catalog-input", destination: "hyprland-catalog", anchor: "catalog-input", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "input", catalogModule: ""},
            {tag: "catalog-input-defaults", destination: "hyprland-catalog", anchor: "catalog-input-defaults", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "input", catalogModule: "input"},
            {tag: "catalog-input-gestures", destination: "hyprland-catalog", anchor: "catalog-input-gestures", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "input", catalogModule: "gestures"},
            {tag: "catalog-windows", destination: "hyprland-catalog", anchor: "catalog-windows", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: ""},
            {tag: "catalog-windows-general", destination: "hyprland-catalog", anchor: "catalog-windows-general", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: "general"},
            {tag: "catalog-windows-layout", destination: "hyprland-catalog", anchor: "catalog-windows-layout", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: "layout"},
            {tag: "catalog-windows-dwindle", destination: "hyprland-catalog", anchor: "catalog-windows-dwindle", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: "dwindle"},
            {tag: "catalog-windows-master", destination: "hyprland-catalog", anchor: "catalog-windows-master", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: "master"},
            {tag: "catalog-windows-scrolling", destination: "hyprland-catalog", anchor: "catalog-windows-scrolling", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: "scrolling"},
            {tag: "catalog-windows-group", destination: "hyprland-catalog", anchor: "catalog-windows-group", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "windows", catalogModule: "group"},
            {tag: "catalog-shortcuts", destination: "hyprland-catalog", anchor: "catalog-shortcuts", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "shortcuts", catalogModule: ""},
            {tag: "catalog-shortcuts-binds", destination: "hyprland-catalog", anchor: "catalog-shortcuts-binds", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "shortcuts", catalogModule: "binds"},
            {tag: "catalog-system", destination: "hyprland-catalog", anchor: "catalog-system", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: ""},
            {tag: "catalog-system-misc", destination: "hyprland-catalog", anchor: "catalog-system-misc", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "misc"},
            {tag: "catalog-system-render", destination: "hyprland-catalog", anchor: "catalog-system-render", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "render"},
            {tag: "catalog-system-xwayland", destination: "hyprland-catalog", anchor: "catalog-system-xwayland", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "xwayland"},
            {tag: "catalog-system-opengl", destination: "hyprland-catalog", anchor: "catalog-system-opengl", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "opengl"},
            {tag: "catalog-system-quirks", destination: "hyprland-catalog", anchor: "catalog-system-quirks", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "quirks"},
            {tag: "catalog-system-debug", destination: "hyprland-catalog", anchor: "catalog-system-debug", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "debug"},
            {tag: "catalog-system-experimental", destination: "hyprland-catalog", anchor: "catalog-system-experimental", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "system", catalogModule: "experimental"},
            {tag: "catalog-session", destination: "hyprland-catalog", anchor: "catalog-session", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "session", catalogModule: ""},
            {tag: "catalog-session-ecosystem", destination: "hyprland-catalog", anchor: "catalog-session-ecosystem", page: "hyprland", hyprlandSection: "catalog", catalogCategory: "session", catalogModule: "ecosystem"}
        ];
    }

    function test_anchoredDestinations(data) {
        const application = createRoute(data.destination, data.anchor);
        verifyRoute(application, data);
    }

    function test_desktopShortcutsReturnToTheirOriginalPane() {
        const app = createTemporaryObject(mainComponent, this, { visible: true, width: 1032, height: 736 });
        verify(app);
        app.requestActivate();
        tryCompare(app, "active", true);
        const status = findChild(app, "shellHealthWarning");
        status.fallbackAvailable = false;
        status.coordinatorFailedUnits = [];
        status.coordinatorAvailable = true;
        status.coordinatorHealthy = true;
        compare(status.warningVisible, false);
        const quick = findChild(app, "quickServiceStatus");
        const advanced = findChild(app, "desktopStatusButton");
        compare(quick.text, "Desktop ready");
        compare(advanced.text, quick.text);
        compare(advanced.statusColor, quick.statusColor);
        for (const route of [["quickSecondary", "colors"], ["quickAdvanced", "appearance"], ["quickFrame", "frame"]]) {
            const placement = route[1] === "frame";
            app.placement = placement;
            const button = findChild(app, route[0]);
            verify(button.visible);
            button.click();
            tryCompare(app, "currentPage", route[1]);
            compare(app.landing, false);
            tryCompare(findChild(app, "settingsSidebar"), "width", app.sidebarWidth);
            if (route[1] === "appearance") {
                status.coordinatorAvailable = false;
                tryCompare(status, "warningVisible", true);
                tryCompare(quick, "text", "Status unavailable");
                compare(advanced.text, quick.text);
                compare(advanced.statusColor, quick.statusColor);
                const notice = findChild(app, "appearancePreviewFallback");
                tryCompare(notice, "visible", true);
                verify(findChild(app, "appearanceStickyPreview").height < 80);
            }
            if (route[1] === "colors")
                findChild(app, "colorsBackButton").click();
            else
                keyClick(Qt.Key_Left, Qt.AltModifier);
            tryCompare(app, "landing", true);
            compare(app.placement, placement);
        }

        app.settingsSearch = {query: text => [
            {title: "Frame", subtitle: "Bar & dock", destination: "frame", anchor: ""}
        ]};
        keyClick(Qt.Key_F, Qt.ControlModifier);
        tryCompare(findChild(app, "settingsFinder"), "activeFocus", true);
        keyClick(Qt.Key_F);
        tryCompare(findChild(app, "settingsResults"), "count", 1);
        keyClick(Qt.Key_Return);
        tryCompare(app, "currentPage", "frame");
        app.goBack();
        compare(app.currentPage, "home");
        verify(app.detailed);
        app.goBack();
        verify(app.landing && app.placement);
    }

    function test_keyboardSearchAndFreshOptionFilters() {
        const application = createTemporaryObject(mainComponent, this, {
            visible: true,
            settingsSearch: {query: text => [
                {title: "Dock", subtitle: "Layout", destination: "dock", anchor: ""},
                {title: "Blur", subtitle: "Visuals", destination: "hyprland-catalog",
                    anchor: "catalog-appearance-decoration", optionKey: "hyprland.decoration.blur.variant"}
            ]}
        });
        verify(application);
        application.requestActivate();
        tryCompare(application, "active", true);
        const field = findChild(application, "settingsFinder");
        const list = findChild(application, "settingsResults");
        const catalog = findChild(application, "hyprlandCatalogPage");
        catalog.tierFilter = "expert";
        catalog.searchText = "stale";
        keyClick(Qt.Key_F, Qt.ControlModifier);
        tryCompare(field, "activeFocus", true);
        keyClick(Qt.Key_B);
        tryCompare(list, "count", 2);
        keyClick(Qt.Key_Escape);
        compare(field.text, "");
        keyClick(Qt.Key_B);
        tryCompare(list, "currentIndex", 0);
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 1);
        keyClick(Qt.Key_Return);
        tryCompare(application, "hyprlandSection", "catalog");
        compare(catalog.searchText, "hyprland.decoration.blur.variant");
        compare(catalog.tierFilter, "all");
        compare(catalog.selectedModule, "decoration");
        compare(field.text, "");
        verify(application.openSettingsRoute("hyprland-catalog", "catalog-windows-layers"));
        compare(catalog.selectedModule, "layers");
        compare(catalog.searchText, "");
        compare(application.openSettingsRoute("network", "credentials"), true);
        compare(application.networkSection, "credentials");
        compare(application.openSettingsRoute("network", ""), true);
        compare(application.networkSection, "");
    }

    function test_sharedPagesRestoreTheirPriorSelection() {
        const app = createTemporaryObject(mainComponent, this, { visible: true });
        verify(app);
        verify(app.openSettingsRoute("appearance", "animations"));
        const appearance = findChild(app, "appearancePage");
        compare(appearance.appearanceTabIndex, 1);
        verify(app.openSettingsRoute("appearance", "visuals"));
        compare(appearance.appearanceTabIndex, 0);
        app.goBack();
        compare(appearance.appearanceTabIndex, 1);
        compare(app.navigationItem(app.currentPage).objectName, "animationsNavigationItem");

        verify(app.openSettingsRoute("bar", "widgets"));
        const viewport = findChild(app, "barOptionsScrollView").contentItem;
        tryVerify(() => viewport.contentY > 0);
        const first = viewport.contentY;
        verify(app.openSettingsRoute("bar", "tray"));
        tryVerify(() => Math.abs(viewport.contentY - first) > 10);
        app.goBack();
        tryVerify(() => Math.abs(viewport.contentY - first) <= 1);
        compare(app.navigationItem(app.currentPage).objectName, "widgetsNavigationItem");
        app.filePreferences = {values: {}};
        verify(app.openSettingsRoute("components", "files"));
        const savedLogins = findChild(app, "filesShareCredentials");
        verify(savedLogins.enabled);
        savedLogins.click();
        tryCompare(app, "networkSection", "credentials");
        compare(app.expandedGroup, "privacy");
        findChild(app, "credentialsBack").click();
        tryCompare(app, "currentPage", "files");
        verify(app.openSettingsRoute("notifications", ""));
        findChild(app, "notificationLockPrivacy").click();
        tryCompare(app, "currentPage", "lock-login");
        compare(app.expandedGroup, "privacy");
        verify(app.openSettingsRoute("network", "firewall"));
        findChild(app, "sharingGroup").click();
        findChild(app, "networkNavigationItem").click();
        compare(app.currentPage, "network");
        compare(app.networkSection, "");
        compare(app.expandedGroup, "sharing");
    }

    function test_homeAndBackRetainDraftFilters() {
        const app = createTemporaryObject(mainComponent, this, {
            visible: true, width: 640, height: 480
        });
        verify(app);
        compare(app.currentPage, "home");
        verify(app.landing);
        findChild(app, "settingsCatalog").click();
        const preview = findChild(app, "homeDesktopPreview");
        tryVerify(() => preview.visible && preview.width > 0 && preview.height > 0);
        const menu = findChild(app, "settingsSidebar");
        compare(menu.visible, false);
        app.focusSearch();
        tryCompare(menu, "visible", true);
        app.goBack();
        compare(menu.visible, false);
        const links = findChild(app, "homeLinks");
        verify(links);
        compare(links.itemAt(3).objectName, "homeLink-input");
        links.itemAt(3).click();
        tryCompare(app, "currentPage", "input");
        wait(0);
        app.openSettingsRoute("hyprland-catalog", "catalog-input-gestures");
        const catalog = findChild(app, "hyprlandCatalogPage");
        catalog.tierFilter = "changed";
        catalog.searchText = "swipe";
        wait(0);
        app.openSettingsRoute("network", "credentials");
        wait(0);
        app.goBack();
        compare(app.currentPage, "hyprland");
        compare(catalog.selectedModule, "gestures");
        compare(catalog.searchText, "swipe");
        compare(catalog.tierFilter, "changed");
        app.goBack();
        compare(app.currentPage, "input");
        app.goBack();
        compare(app.currentPage, "home");
    }

    function test_rejectsUnknownCombinationsWithoutNavigation() {
        const application = createTemporaryObject(mainComponent, this);
        verify(application !== null);
        compare(application.currentPage, "home");
        compare(application.openSettingsRoute("../../Main.qml", ""), false);
        compare(application.openSettingsRoute("bar", "web"), false);
        compare(application.openSettingsRoute("hyprland-catalog", "render"), false);
        compare(application.currentPage, "home");
        compare(application.hyprlandSection, "overview");
    }

    function test_navigationPreservesExistingDraftAndConflictState() {
        const application = createTemporaryObject(mainComponent, this);
        verify(application !== null);
        const launcher = application.launcherSettingsPage;
        const appearance = findChild(application, "appearancePage");
        verify(launcher !== null);
        verify(appearance !== null);

        launcher.projectionInitialized = true;
        launcher.trustedFavoriteDesktopIds = ["one.desktop"];
        launcher.draftFavoriteDesktopIds = ["two.desktop"];
        launcher.externalChangeWhileEditing = true;
        appearance.externalChangeWhileEditing = true;

        compare(application.openSettingsRoute("searchd", "web"), true);
        compare(launcher.currentSection, "web");
        compare(launcher.draftFavoriteDesktopIds, ["two.desktop"]);
        compare(launcher.externalChangeWhileEditing, true);
        compare(application.openSettingsRoute("appearance", "animations"), true);
        compare(appearance.externalChangeWhileEditing, true);
    }

    function test_keyboardLayoutsShareTheInputEditor() {
        const app = createRoute("input", "global");
        app.visible = true;
        const input = findChild(app, "inputPage");
        const catalog = findChild(app, "hyprlandCatalogPage");
        const editor = findChild(app, "keyboardLayoutsDialog");
        verify(input && catalog && editor);
        // Native Qt sequence wrappers must be converted before validation.
        for (const list of [input.inputOptions, input.inputGestureActions,
                            input.inputGestures, input.inputGestureCompatibility])
            verify(Array.isArray(list));
        findChild(input, "inputKeyboardLayouts").click();
        tryCompare(editor, "opened", true);
        verify(!editor.canSave);
        editor.reject();
        editor.advancedRequested();
        compare(app.currentPage, "hyprland");
        compare(catalog.categoryId, "input");
        compare(catalog.selectedModule, "input");
        compare(catalog.searchText, "input:kb_");
        findChild(catalog, "catalogKeyboardLayouts").click();
        tryCompare(editor, "opened", true);
        editor.reject();
    }

    function test_lockLoginRouteRevealsSidebarSelection() {
        const application = createTemporaryObject(mainComponent, this, {
            visible: true, width: 640, height: 480
        });
        verify(application !== null);
        const sidebar = application.sidebarNavigationFlickable;
        const item = findChild(application, "lockLoginNavigationItem");
        verify(item !== null);
        verify(application.landing);
        findChild(application, "settingsCatalog").click();
        tryCompare(application, "landing", false);
        findChild(application, "navigationMenu").click();
        tryVerify(() => sidebar.height > 0 && sidebar.contentHeight > sidebar.height);
        tryCompare(findChild(application, "settingsSidebar"), "visible", true);
        sidebar.contentY = 0;
        compare(application.openSettingsRoute("lock-login", ""), true);
        compare(application.currentPage, "lock-login");
        verify(item.checked);
        compare(application.navigationItem("lock-login"), item);
        compare(application.menuOpen, false);
        findChild(application, "navigationMenu").click();
        tryVerify(() => item.mapToItem(sidebar, 0, 0).y >= 0
            && item.mapToItem(sidebar, 0, item.height).y <= sidebar.height + 1);
    }

    function test_deepSectionsAreRevealedInVisibleWindow_data() {
        return [
            {
                tag: "night-light",
                destination: "appearance",
                anchor: "night-light",
                scrollName: "appearanceOptionsScrollView"
            },
            {
                tag: "appearance-animations",
                destination: "appearance",
                anchor: "animations",
                scrollName: "appearanceOptionsScrollView"
            },
            {
                tag: "windows-master",
                destination: "windows",
                anchor: "master",
                scrollName: "windowsOptionsScrollView"
            }
        ];
    }

    function test_deepSectionsAreRevealedInVisibleWindow(data) {
        const application = createTemporaryObject(mainComponent, this, {
            visible: true,
            startupRouteRequested: true,
            startupRouteDestination: data.destination,
            startupRouteAnchor: data.anchor
        });
        verify(application !== null);
        compare(application.startupRouteApplied, true);
        const scroll = findChild(application, data.scrollName);
        verify(scroll !== null);
        tryVerify(() => scroll.contentItem.height > 0
                  && scroll.contentItem.contentHeight
                     > scroll.contentItem.height);
        tryVerify(() => scroll.contentItem.contentY > 0);
        if (data.anchor === "night-light") {
            const card = findChild(application, "nightLightCard");
            const aligned = () => Math.abs(card.mapToItem(scroll.contentItem, 0, 0).y) <= 1;
            tryVerify(aligned);
            const page = findChild(application, "appearancePage");
            const preview = findChild(page, "appearanceStickyPreview");
            compare(preview.visible, false);
            // A compositor status arriving after the first frame must not
            // scroll the linked control out of view.
            page.managementState = "conflict";
            wait(50);
            verify(aligned());
            page.shellAppearanceMode = "automatic";
            page.shellAppearanceAutomationSource = "night-light";
            waitForRendering(page);
            tryVerify(aligned);
            application.currentPage = "power";
            tryCompare(page, "nightLightRoute", false);
            application.currentPage = "appearance";
            tryCompare(preview, "visible", true);
        }
    }
}
