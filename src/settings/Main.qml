pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }
    Binding { target: LockClient; property: "active"; value: root.visible && root.currentPage === "lock-login" }
    Binding { target: IdleLockClient; property: "active"; value: root.visible && root.currentPage === "lock-login" }
    Binding { target: LoginClient; property: "active"; value: root.visible && root.currentPage === "lock-login" }
    Binding { target: AccountsClient; property: "active"; value: root.visible && root.currentPage === "online-accounts" }

    width: 1080
    height: 720
    minimumWidth: 620
    minimumHeight: 480
    visible: true
    title: qsTr("HyprShelld Settings")
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily

    component NavigationBackground: Rectangle {
        id: navigation
        required property ShellItemDelegate control

        radius: ControlMetrics.fieldRadius
        color: control.checked ? Qt.alpha(control.palette.highlight, 0.18)
            : control.hovered ? Qt.alpha(control.palette.text, 0.06) : "transparent"
        border.width: control.activeFocus ? 2
            : ControlMetrics.precise && control.hovered ? 1 : 0
        border.color: control.palette.highlight

        Rectangle {
            anchors.left: parent.left
            anchors.leftMargin: 5
            anchors.verticalCenter: parent.verticalCenter
            width: 3
            height: 24
            radius: 2
            visible: navigation.control.checked
            color: navigation.control.palette.highlight
        }
    }

    readonly property real sidebarWidth: Math.min(232, Math.max(196, width * 0.22))
    readonly property var sidebarNavigationFlickable: sidebarNavigationScroll.contentItem
    readonly property bool previewDockVisible: {
        const dockState = CoordinatorClient.componentStates["hyprshelld-dockd.service"];
        return ConfigClient.dockEnabled && (!CoordinatorClient.available
            || (dockState !== "inactive" && dockState !== "failed"));
    }
    readonly property var dockPins: ConfigClient.dockPinnedDesktopIds.map(id =>
        launcherPage.applicationCache[id] || { desktopId: id, name: id, iconSource: "" })

    function placementConflicts(component: string, framed: bool, revision: string): var {
        const reasons = {};
        if (revision && ConfigClient.available && ConfigClient.standaloneBarEdgeSupported) {
            for (const edge of ["top", "bottom", "left", "right"])
                reasons[edge] = ConfigClient.edgeConflict(component, framed, edge);
        }
        return reasons;
    }

    Connections {
        target: LauncherController.applicationModel
        function onModelReset() { Qt.callLater(launcherPage.cacheVisibleApplications); }
        function onDataChanged() { Qt.callLater(launcherPage.cacheVisibleApplications); }
    }

    property bool startupRouteRequested: false
    property string startupRouteDestination: ""
    property string startupRouteAnchor: ""
    property bool startupRouteApplied: false
    property string networkSection: ""
    property string powerInstanceId: ""
    property string currentPage: "bar"
    property string hyprlandSection: "overview"
    property string hyprlandCategory: "appearance"
    readonly property alias launcherSettingsPage: launcherPage
    property string lastEffectiveThemeMode: ""
    property bool shellAppearanceRequestPending: false
    property string shellAppearanceRequestError: ""
    readonly property string launcherDraftNavigationState: root.launcherSettingsPage.externalChangeWhileEditing ? "conflict" : root.launcherSettingsPage.draftDirty ? "dirty" : "clean"
    readonly property string wallpaperDraftNavigationState: wallpaperPage.externalChangeWhileEditing ? "conflict" : wallpaperPage.draftDirty ? "dirty" : "clean"
    readonly property string appearanceDraftNavigationState: appearancePage.externalChangeWhileEditing || colorsPage.externalChangeWhileEditing || appearancePage.typographyConflict ? "conflict" : appearancePage.draftDirty || colorsPage.draftDirty || appearancePage.typographyDirty ? "dirty" : "clean"
    readonly property string lockLoginDraftNavigationState: lockLoginPage.externalChangeWhileEditing || lockLoginPage.idleConflict ? "conflict" : lockLoginPage.draftDirty || lockLoginPage.idleDirty ? "dirty" : "clean"
    readonly property string inputDraftNavigationState: inputPage.externalChangeWhileEditing ? "conflict" : inputPage.draftDirty ? "dirty" : "clean"
    readonly property string windowsDraftNavigationState: windowsLayoutPage.externalChangeWhileEditing ? "conflict" : windowsLayoutPage.draftDirty ? "dirty" : "clean"
    readonly property string workspacesDraftNavigationState: workspacesPage.externalChangeWhileEditing ? "conflict" : workspacesPage.draftDirty ? "dirty" : "clean"
    readonly property string rulesDraftNavigationState: rulesPage.externalChangeWhileEditing ? "conflict" : rulesPage.draftDirty ? "dirty" : "clean"
    readonly property string advancedDraftNavigationState: advancedPage.externalChangeWhileEditing ? "conflict" : advancedPage.draftDirty ? "dirty" : "clean"
    readonly property bool sharedCompositorMutationBusy: ConfigClient.busy || CompositorClient.sharedBorderSyncState === "pending" || CompositorClient.sharedSpacingSyncState === "pending"
    readonly property bool sharedBorderCompositorRevisionVerified: /^(0|[1-9][0-9]*)$/.test(ConfigClient.revisionToken) && /^(0|[1-9][0-9]*)$/.test(CompositorClient.sharedBorderSourceRevisionToken) && ConfigClient.revisionToken === CompositorClient.sharedBorderSourceRevisionToken
    readonly property bool sharedSpacingCompositorRevisionVerified: /^(0|[1-9][0-9]*)$/.test(ConfigClient.revisionToken) && /^(0|[1-9][0-9]*)$/.test(CompositorClient.sharedSpacingSourceRevisionToken) && ConfigClient.revisionToken === CompositorClient.sharedSpacingSourceRevisionToken
    readonly property bool sharedCompositorRevisionVerified: root.sharedBorderCompositorRevisionVerified && root.sharedSpacingCompositorRevisionVerified
    readonly property bool sharedBorderCompositorApplySettled: (!ConfigClient.syncHyprlandWindowBorders && CompositorClient.sharedBorderSyncState === "override") || (ConfigClient.syncHyprlandWindowBorders && (CompositorClient.sharedBorderSyncState === "saved" || CompositorClient.sharedBorderSyncState === "current"))
    readonly property bool sharedSpacingCompositorApplySettled: CompositorClient.sharedSpacingSyncState === "saved" || (!ConfigClient.syncHyprlandWindowSpacing && CompositorClient.sharedSpacingSyncState === "override") || (ConfigClient.syncHyprlandWindowSpacing && CompositorClient.sharedSpacingSyncState === "current")
    readonly property bool sharedCompositorApplySettled: root.sharedBorderCompositorApplySettled && root.sharedSpacingCompositorApplySettled
    readonly property bool sharedCompositorApplySafe: ConfigClient.available && CompositorClient.available && !root.sharedCompositorMutationBusy && root.sharedCompositorRevisionVerified && root.sharedCompositorApplySettled
    readonly property string workspaceComponentId: "io.github.coastlinesec.hyprshelld.workspace-switcher"
    readonly property string timeComponentId: "io.github.coastlinesec.hyprshelld.time"
    readonly property string emaildComponentId: "io.github.coastlinesec.hyprshelld.emaild"
    readonly property bool clockPreviewEnabled: clockVisibleInSnapshot(ComponentConfigClient.snapshot,
        ComponentManagerClient.components, ComponentManagerClient.available,
        ComponentConfigClient.available && ComponentConfigClient.catalogAvailable,
        ComponentManagerClient.catalogDigest, ComponentConfigClient.catalogDigest)
    readonly property string workspaceInstanceId: "7b4e2329-4320-4e15-894d-218fa690d782"
    readonly property var workspaceDefaults: ({
            showIdentifiers: true,
            showNames: false,
            showApplications: false,
            maximumApplications: 3,
            occupiedOnly: false,
            scrollMode: "disabled"
        })
    readonly property var workspaceInstanceState: workspaceSettingsFromSnapshot(ComponentConfigClient.snapshot)
    readonly property var workspaceComponentState: workspaceComponentStateFromServices(ComponentManagerClient.available, ComponentManagerClient.catalogDigest, ComponentManagerClient.components, ComponentConfigClient.available, ComponentConfigClient.catalogAvailable, ComponentConfigClient.catalogDigest, ComponentConfigClient.snapshot)
    readonly property var emaildComponentState: applicationComponentStateFromServices(
        root.emaildComponentId, ComponentManagerClient.available,
        ComponentManagerClient.catalogDigest, ComponentManagerClient.components,
        ComponentConfigClient.available, ComponentConfigClient.catalogAvailable,
        ComponentConfigClient.catalogDigest, ComponentConfigClient.snapshot)
    readonly property int failedComponentCount: shellHealthWarning.failedComponentCount
    readonly property string desktopStatusText: {
        if (shellRuntimeStatus.available) {
            if (shellRuntimeStatus.targetState === "inactive")
                return qsTr("Desktop services stopped");
            if (shellRuntimeStatus.targetState === "deactivating")
                return qsTr("Stopping desktop services…");
            if (shellRuntimeStatus.targetState === "activating")
                return qsTr("Starting desktop services…");
        }
        if (CoordinatorClient.available) {
            if (CoordinatorClient.healthy) {
                const services = shellHealthWarning.serviceDetails;
                if (services.some(row => row.state === "activating" || row.state === "deactivating"))
                    return qsTr("Updating desktop services…");
                const stopped = services.filter(row => row.state === "inactive").length;
                if (stopped > 0)
                    return stopped === 1 ? qsTr("1 desktop service stopped")
                        : qsTr("%1 desktop services stopped").arg(stopped);
                return qsTr("Desktop ready");
            }
            return failedComponentCount === 1 ? qsTr("1 component failed") : qsTr("%1 components failed").arg(failedComponentCount);
        }
        if (shellRuntimeStatus.busy && !shellRuntimeStatus.available)
            return qsTr("Checking services…");
        if (shellRuntimeStatus.available) {
            if (failedComponentCount === 1)
                return qsTr("1 component failed");
            if (failedComponentCount > 1)
                return qsTr("%1 components failed").arg(failedComponentCount);
            return qsTr("Health service unavailable");
        }
        return qsTr("Status unavailable");
    }
    readonly property color desktopStatusColor: {
        if (shellHealthWarning.targetQuiescing)
            return root.palette.placeholderText;
        if (failedComponentCount > 0)
            return ShellTheme.error;
        if (shellHealthWarning.serviceDetails.some(row => row.state === "inactive"))
            return root.palette.placeholderText;
        if (CoordinatorClient.available && CoordinatorClient.healthy)
            return ShellTheme.success;
        return ShellTheme.warning;
    }

    function appearanceCompositorError(operation) {
        return operation === "appearance-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function inputCompositorError(operation) {
        return operation === "input-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function windowsCompositorError(operation) {
        return operation === "windows-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function workspacesCompositorError(operation) {
        return operation === "workspaces-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function rulesCompositorError(operation) {
        return operation === "rules-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function advancedCompositorError(operation) {
        return operation === "advanced-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function hyprlandOptionsCompositorError(operation) {
        return operation === "options-save" || operation === "options-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function bindingsCompositorError(operation) {
        return operation === "bindings-save" || operation === "bindings-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function inputDevicesCompositorError(operation) {
        return operation === "input-devices-save" || operation === "input-devices-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function environmentCompositorError(operation) {
        return operation === "environment-save" || operation === "environment-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function permissionsCompositorError(operation) {
        return operation === "permissions-save" || operation === "permissions-apply" || operation === "compositor-apply" || operation === "recover";
    }

    function openHyprlandSection(section) {
        root.hyprlandSection = section;
        root.currentPage = "hyprland";
    }

    function openHyprlandSurface(pageId) {
        if (["displays", "workspaces", "rules"].includes(pageId)) {
            root.currentPage = pageId;
            return;
        }
        if (pageId === "input-devices") {
            root.openHyprlandSection("devices");
            return;
        }
        if (["bindings", "environment", "permissions"].includes(pageId)) {
            root.openHyprlandSection(pageId);
            return;
        }
        if (["appearance", "input", "windows", "advanced"].includes(pageId))
            root.currentPage = pageId;
    }

    function openSharedBorderSettings() {
        root.currentPage = "bar";
        Qt.callLater(() => barPage.revealSharedBorderSettings());
    }

    function openHyprlandCatalogRoute(anchor) {
        let category = "";
        let module = "";
        switch (anchor) {
        case "catalog-appearance":
            category = "appearance";
            break;
        case "catalog-appearance-animations":
            category = "appearance";
            module = "animations";
            break;
        case "catalog-appearance-decoration":
            category = "appearance";
            module = "decoration";
            break;
        case "catalog-appearance-cursor":
            category = "appearance";
            module = "cursor";
            break;
        case "catalog-input":
            category = "input";
            break;
        case "catalog-input-defaults":
            category = "input";
            module = "input";
            break;
        case "catalog-input-gestures":
            category = "input";
            module = "gestures";
            break;
        case "catalog-windows":
            category = "windows";
            break;
        case "catalog-windows-general":
            category = "windows";
            module = "general";
            break;
        case "catalog-windows-layout":
            category = "windows";
            module = "layout";
            break;
        case "catalog-windows-dwindle":
            category = "windows";
            module = "dwindle";
            break;
        case "catalog-windows-master":
            category = "windows";
            module = "master";
            break;
        case "catalog-windows-scrolling":
            category = "windows";
            module = "scrolling";
            break;
        case "catalog-windows-group":
            category = "windows";
            module = "group";
            break;
        case "catalog-shortcuts":
            category = "shortcuts";
            break;
        case "catalog-shortcuts-binds":
            category = "shortcuts";
            module = "binds";
            break;
        case "catalog-system":
            category = "system";
            break;
        case "catalog-system-misc":
            category = "system";
            module = "misc";
            break;
        case "catalog-system-render":
            category = "system";
            module = "render";
            break;
        case "catalog-system-xwayland":
            category = "system";
            module = "xwayland";
            break;
        case "catalog-system-opengl":
            category = "system";
            module = "opengl";
            break;
        case "catalog-system-quirks":
            category = "system";
            module = "quirks";
            break;
        case "catalog-system-debug":
            category = "system";
            module = "debug";
            break;
        case "catalog-system-experimental":
            category = "system";
            module = "experimental";
            break;
        case "catalog-session":
            category = "session";
            break;
        case "catalog-session-ecosystem":
            category = "session";
            module = "ecosystem";
            break;
        default:
            return false;
        }

        root.hyprlandCategory = category;
        hyprlandCatalogPage.selectedModule = module;
        root.hyprlandSection = "catalog";
        root.currentPage = "hyprland";
        return true;
    }

    function openSettingsRoute(destination, anchor) {
        switch (destination) {
        case "online-accounts":
            if (anchor.length !== 0) return false;
            root.currentPage = "online-accounts";
            return true;
        case "lock-login":
            if (anchor.length !== 0) return false;
            root.currentPage = "lock-login";
            return true;
        case "time":
            if (anchor.length !== 0)
                return false;
            root.currentPage = "time";
            return true;
        case "network":
            if (!["", "ip", "firewall", "traffic", "vpn", "hotspot"].includes(anchor)) return false;
            root.networkSection = anchor;
            root.currentPage = "network";
            return true;
        case "power":
        case "bluetooth":
        case "authentication":
        case "screen-sharing":
        case "audio":
        case "notifications":
        case "dock":
        case "frame":
            if (anchor.length !== 0) return false;
            root.currentPage = destination;
            return true;
        case "bar":
            if (anchor.length !== 0)
                return false;
            root.currentPage = "bar";
            return true;
        case "searchd": {
            let section = "";
            switch (anchor) {
            case "":
                break;
            case "experience":
                section = "experience";
                break;
            case "open-full-launcher":
            case "open-search-bar":
                section = "experience";
                break;
            case "applications":
                section = "applications";
                break;
            case "files-and-folders":
                section = "files";
                break;
            case "web":
                section = "web";
                break;
            default:
                return false;
            }
            if (section.length > 0 && !launcherPage.selectSection(section))
                return false;
            root.currentPage = "launcher";
            return true;
        }
        case "appearance":
            if (!["", "visuals", "animations", "colors", "night-light"].includes(anchor))
                return false;
            if (anchor === "colors") {
                root.currentPage = "colors";
                return true;
            }
            root.currentPage = "appearance";
            if (anchor === "night-light") {
                appearancePage.revealNightLight();
                return true;
            }
            if (anchor.length > 0
                    && !appearancePage.revealRouteTab(
                        anchor === "visuals" ? 0 : 1)) {
                return false;
            }
            return true;
        case "wallpaper":
            if (anchor.length !== 0)
                return false;
            root.currentPage = "wallpaper";
            return true;
        case "input":
            if (!["", "global", "devices", "gestures"].includes(anchor))
                return false;
            if (anchor.length > 0)
                inputPage.inputTabIndex = ["global", "devices", "gestures"].indexOf(anchor);
            root.currentPage = "input";
            return true;
        case "displays":
            if (anchor.length !== 0)
                return false;
            root.currentPage = "displays";
            return true;
        case "windows":
            if (!["", "dwindle", "master", "scrolling"].includes(anchor))
                return false;
            root.currentPage = "windows";
            if (anchor.length > 0
                    && !windowsLayoutPage.revealRouteEngine(
                        ["dwindle", "master", "scrolling"].indexOf(anchor))) {
                return false;
            }
            return true;
        case "workspaces":
            if (!["", "behavior", "workspace-rules"].includes(anchor))
                return false;
            if (anchor.length > 0)
                workspacesPage.workspacesTabIndex = anchor === "behavior" ? 0 : 1;
            root.currentPage = "workspaces";
            return true;
        case "bindings":
            if (!["", "shortcuts", "submaps"].includes(anchor))
                return false;
            if (anchor.length > 0)
                bindingsPage.currentTab = anchor === "shortcuts" ? 0 : 1;
            root.hyprlandSection = "bindings";
            root.currentPage = "hyprland";
            return true;
        case "rules":
            if (!["", "window-rules", "layer-rules"].includes(anchor))
                return false;
            if (anchor.length > 0)
                rulesPage.rulesTabIndex = anchor === "window-rules" ? 0 : 1;
            root.currentPage = "rules";
            return true;
        case "advanced":
            if (anchor.length !== 0)
                return false;
            root.currentPage = "advanced";
            return true;
        case "components":
            if (anchor.length !== 0)
                return false;
            root.currentPage = "components";
            return true;
        case "hyprland-overview":
            if (anchor.length !== 0)
                return false;
            root.hyprlandSection = "overview";
            root.currentPage = "hyprland";
            return true;
        case "hyprland-catalog":
            return root.openHyprlandCatalogRoute(anchor);
        case "input-devices":
            if (anchor.length !== 0)
                return false;
            root.hyprlandSection = "devices";
            root.currentPage = "hyprland";
            return true;
        case "environment":
            if (anchor.length !== 0)
                return false;
            root.hyprlandSection = "environment";
            root.currentPage = "hyprland";
            return true;
        case "permissions":
            if (anchor.length !== 0)
                return false;
            root.hyprlandSection = "permissions";
            root.currentPage = "hyprland";
            return true;
        default:
            return false;
        }
    }

    function displaysCompositorError(operation) {
        return operation === "adopt" || operation === "display-preview" || operation === "display-confirm" || operation === "display-revert" || operation === "display-refresh" || operation === "compositor-apply";
    }

    function navigationItem(page) {
        if (page === "online-accounts")
            return onlineAccountsNavigationItem;
        if (page === "time")
            return timeNavigationItem;
        if (page === "lock-login")
            return lockLoginNavigationItem;
        const layoutIndex = layoutNavigation.model.indexOf(page);
        if (layoutIndex >= 0)
            return layoutNavigation.itemAt(layoutIndex);
        if (page === "bar")
            return barNavigationItem;
        if (page === "launcher")
            return launcherNavigationItem;
        if (page === "hyprland") {
            return root.hyprlandSection === "bindings" ? keyboardShortcutsNavigationItem : hyprlandNavigationItem;
        }
        if (page === "appearance")
            return appearanceNavigationItem;
        if (page === "input")
            return inputNavigationItem;
        if (page === "displays")
            return displaysNavigationItem;
        if (page === "windows")
            return windowsNavigationItem;
        if (page === "workspaces")
            return workspacesNavigationItem;
        if (page === "keyboard-shortcuts")
            return keyboardShortcutsNavigationItem;
        if (page === "rules")
            return rulesNavigationItem;
        if (page === "advanced")
            return advancedNavigationItem;
        if (page === "components")
            return componentsNavigationItem;
        return null;
    }

    function revealNavigationItem(page) {
        const item = root.navigationItem(page);
        const flickable = root.sidebarNavigationFlickable;
        if (!item || !flickable || item.height <= 0)
            return;
        const top = item.y;
        const bottom = top + item.height;
        if (top < flickable.contentY) {
            flickable.contentY = top;
        } else if (bottom > flickable.contentY + flickable.height) {
            flickable.contentY = Math.max(0, bottom - flickable.height);
        }
    }

    onCurrentPageChanged: Qt.callLater(() => root.revealNavigationItem(root.currentPage))
    onHyprlandSectionChanged: Qt.callLater(() => root.revealNavigationItem(root.currentPage))

    function appearanceValuesWithSharedVisual(values) {
        let resolved = null;
        try {
            resolved = JSON.parse(JSON.stringify(values));
        } catch (error) {
            return values;
        }
        if (!resolved || typeof resolved !== "object" || Array.isArray(resolved)) {
            return values;
        }
        if (ConfigClient.syncHyprlandWindowBorders) {
            resolved["hyprland.general.border_size"] = ConfigClient.shellBorderEnabled ? ConfigClient.shellBorderWidth : 0;
            resolved["hyprland.decoration.rounding"] = ConfigClient.shellBorderRadius;
        }
        if (ConfigClient.syncHyprlandWindowSpacing) {
            const inner = ConfigClient.shellInnerSpacing;
            const outer = ConfigClient.shellOuterSpacing;
            resolved["hyprland.general.gaps_in"] = [inner, inner, inner, inner];
            resolved["hyprland.general.gaps_out"] = [0, outer, outer, outer];
        }
        return resolved;
    }

    function appearanceValuesWithSharedBorder(values) {
        return root.appearanceValuesWithSharedVisual(values);
    }

    function isWorkspaceSettings(settings) {
        if (!settings || typeof settings !== "object" || Array.isArray(settings)) {
            return false;
        }
        if (typeof settings.showIdentifiers !== "boolean" || typeof settings.showNames !== "boolean" || typeof settings.showApplications !== "boolean" || typeof settings.occupiedOnly !== "boolean") {
            return false;
        }
        if (typeof settings.maximumApplications !== "number" || Math.floor(settings.maximumApplications) !== settings.maximumApplications || settings.maximumApplications < 1 || settings.maximumApplications > 5) {
            return false;
        }
        return ["disabled", "normal", "reversed"].includes(settings.scrollMode);
    }

    function workspaceSettingsFromSnapshot(snapshot) {
        const fallback = {
            valid: false,
            enabled: false,
            showIdentifiers: root.workspaceDefaults.showIdentifiers,
            showNames: root.workspaceDefaults.showNames,
            showApplications: root.workspaceDefaults.showApplications,
            maximumApplications: root.workspaceDefaults.maximumApplications,
            occupiedOnly: root.workspaceDefaults.occupiedOnly,
            scrollMode: root.workspaceDefaults.scrollMode
        };
        if (!snapshot || typeof snapshot !== "object" || Array.isArray(snapshot) || !snapshot.instances || typeof snapshot.instances !== "object" || Array.isArray(snapshot.instances)) {
            return fallback;
        }
        const instance = snapshot.instances[root.workspaceInstanceId];
        if (!instance || typeof instance !== "object" || Array.isArray(instance) || instance.componentId !== root.workspaceComponentId || typeof instance.enabled !== "boolean" || !root.isWorkspaceSettings(instance.settings)) {
            return fallback;
        }
        return {
            valid: true,
            enabled: instance.enabled,
            showIdentifiers: instance.settings.showIdentifiers,
            showNames: instance.settings.showNames,
            showApplications: instance.settings.showApplications,
            maximumApplications: instance.settings.maximumApplications,
            occupiedOnly: instance.settings.occupiedOnly,
            scrollMode: instance.settings.scrollMode
        };
    }

    function catalogComponent(components, componentId) {
        if (!components || typeof components !== "object" || !Number.isInteger(components.length))
            return null;
        for (const component of Array.from(components)) {
            if (component && typeof component === "object" && component.id === componentId) {
                return component;
            }
        }
        return null;
    }

    function clockVisibleInSnapshot(snapshot, components, managerAvailable, configAvailable, managerDigest, configDigest) {
        if (!managerAvailable || !configAvailable || !/^[0-9a-f]{64}$/.test(managerDigest)
                || managerDigest !== configDigest)
            return false;
        const definition = root.catalogComponent(components, root.timeComponentId);
        const desired = snapshot?.components?.[root.timeComponentId];
        if (!definition || definition.type !== "bar-widget" || definition.origin !== "system"
                || !/^[0-9a-f]{64}$/.test(definition.packageDigest || "")
                || desired?.enabled !== true || desired.packageDigest !== definition.packageDigest)
            return false;
        return Object.values(snapshot.instances || {}).some(instance =>
            instance?.componentId === root.timeComponentId && instance.enabled === true
            && TimeWidgetSettings.valid(instance.settings) && instance.settings.displayMode !== "date");
    }

    function workspaceComponentStateFromServices(managerAvailable, managerDigest, components, configAvailable, configCatalogAvailable, configDigest, snapshot) {
        const unavailable = {
            available: false,
            desiredEnabled: false,
            instanceEnabled: false,
            previewEnabled: false,
            packageDigest: ""
        };
        const definition = root.catalogComponent(components, root.workspaceComponentId);
        if (typeof managerDigest !== "string" || managerDigest.length !== 64 || managerDigest !== configDigest || !definition || definition.type !== "bar-widget" || definition.origin !== "system" || typeof definition.packageDigest !== "string" || !/^[0-9a-f]{64}$/.test(definition.packageDigest) || !snapshot || typeof snapshot !== "object" || Array.isArray(snapshot) || !snapshot.components || typeof snapshot.components !== "object" || Array.isArray(snapshot.components)) {
            return unavailable;
        }
        const desired = snapshot.components[root.workspaceComponentId];
        const instance = root.workspaceSettingsFromSnapshot(snapshot);
        if (!desired || typeof desired !== "object" || Array.isArray(desired) || desired.packageDigest !== definition.packageDigest || typeof desired.enabled !== "boolean" || !instance.valid) {
            return unavailable;
        }
        return {
            available: managerAvailable && configAvailable && configCatalogAvailable,
            desiredEnabled: desired.enabled,
            instanceEnabled: instance.enabled,
            previewEnabled: desired.enabled && instance.enabled,
            packageDigest: definition.packageDigest
        };
    }

    function applicationComponentStateFromServices(componentId, managerAvailable,
            managerDigest, components, configAvailable, configCatalogAvailable,
            configDigest, snapshot) {
        const unavailable = { available: false, enabled: false };
        const definition = root.catalogComponent(components, componentId);
        if (!managerAvailable || !configAvailable || !configCatalogAvailable
                || typeof managerDigest !== "string" || managerDigest.length !== 64
                || managerDigest !== configDigest || !definition
                || definition.type !== "shell-application"
                || definition.origin !== "system"
                || typeof definition.packageDigest !== "string"
                || !/^[0-9a-f]{64}$/.test(definition.packageDigest)
                || !snapshot || typeof snapshot !== "object" || Array.isArray(snapshot)
                || !snapshot.components || typeof snapshot.components !== "object"
                || Array.isArray(snapshot.components))
            return unavailable;
        const desired = snapshot.components[componentId];
        if (!desired || typeof desired !== "object" || Array.isArray(desired)
                || desired.packageDigest !== definition.packageDigest
                || typeof desired.enabled !== "boolean")
            return unavailable;
        return { available: true, enabled: desired.enabled };
    }

    function workspaceNaturalSettingsAvailable(state) {
        return state && state.available && (!state.desiredEnabled || state.instanceEnabled);
    }

    function workspaceSnapshotWithSettings(snapshot, showIdentifiers, showNames, showApplications, maximumApplications, occupiedOnly, scrollMode) {
        const settings = {
            showIdentifiers: showIdentifiers,
            showNames: showNames,
            showApplications: showApplications,
            maximumApplications: maximumApplications,
            occupiedOnly: occupiedOnly,
            scrollMode: scrollMode
        };
        if (!root.isWorkspaceSettings(settings))
            return null;

        let replacement = null;
        try {
            replacement = JSON.parse(JSON.stringify(snapshot));
        } catch (error) {
            return null;
        }
        if (!replacement || typeof replacement !== "object" || Array.isArray(replacement) || !replacement.instances || typeof replacement.instances !== "object" || Array.isArray(replacement.instances)) {
            return null;
        }
        const instance = replacement.instances[root.workspaceInstanceId];
        if (!instance || typeof instance !== "object" || Array.isArray(instance) || instance.componentId !== root.workspaceComponentId || !root.isWorkspaceSettings(instance.settings)) {
            return null;
        }
        instance.settings = settings;
        return replacement;
    }

    function replaceWorkspaceSettings(showIdentifiers, showNames, showApplications, maximumApplications, occupiedOnly, scrollMode) {
        const replacement = root.workspaceSnapshotWithSettings(ComponentConfigClient.snapshot, showIdentifiers, showNames, showApplications, maximumApplications, occupiedOnly, scrollMode);
        if (replacement)
            ComponentConfigClient.replaceSnapshot(replacement);
    }

    function resetWorkspaceSettings() {
        root.replaceWorkspaceSettings(root.workspaceDefaults.showIdentifiers, root.workspaceDefaults.showNames, root.workspaceDefaults.showApplications, root.workspaceDefaults.maximumApplications, root.workspaceDefaults.occupiedOnly, root.workspaceDefaults.scrollMode);
    }

    function requestShellAppearanceMode(mode) {
        if (!ConfigClient.available || ConfigClient.busy
                || root.shellAppearanceRequestPending
                || mode === ConfigClient.appearanceMode) {
            return;
        }
        root.shellAppearanceRequestError = "";
        root.shellAppearanceRequestPending = true;
        ConfigClient.setAppearanceMode(mode);
    }

    palette.window: ShellTheme.canvas
    palette.windowText: ShellTheme.onSurface
    palette.base: ShellTheme.card
    palette.alternateBase: ShellTheme.floating
    palette.text: ShellTheme.onSurface
    palette.brightText: ShellTheme.onSurface
    palette.button: ShellTheme.floating
    palette.buttonText: ShellTheme.onSurface
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground
    palette.placeholderText: ShellTheme.onSurfaceMuted
    palette.light: ShellTheme.floating
    palette.midlight: ShellTheme.track
    palette.mid: ShellTheme.outline
    palette.dark: ShellTheme.outlineStrong
    palette.shadow: ShellTheme.shadow
    palette.link: ShellTheme.primary
    palette.linkVisited: ShellTheme.primary
    palette.toolTipBase: ShellTheme.floating
    palette.toolTipText: ShellTheme.onSurface
    palette.disabled.window: ShellTheme.canvas
    palette.disabled.windowText: ShellTheme.onSurfaceDisabled
    palette.disabled.base: ShellTheme.card
    palette.disabled.alternateBase: ShellTheme.floating
    palette.disabled.text: ShellTheme.onSurfaceDisabled
    palette.disabled.brightText: ShellTheme.onSurfaceDisabled
    palette.disabled.button: ShellTheme.floating
    palette.disabled.buttonText: ShellTheme.onSurfaceDisabled
    palette.disabled.highlight: ShellTheme.track
    palette.disabled.highlightedText: ShellTheme.onSurfaceDisabled
    palette.disabled.placeholderText: ShellTheme.onSurfaceDisabled
    palette.disabled.light: ShellTheme.floating
    palette.disabled.midlight: ShellTheme.track
    palette.disabled.mid: ShellTheme.outline
    palette.disabled.dark: ShellTheme.outlineStrong
    palette.disabled.shadow: ShellTheme.shadow
    palette.disabled.link: ShellTheme.onSurfaceDisabled
    palette.disabled.linkVisited: ShellTheme.onSurfaceDisabled
    palette.disabled.toolTipBase: ShellTheme.floating
    palette.disabled.toolTipText: ShellTheme.onSurfaceDisabled

    Component.onCompleted: {
        root.lastEffectiveThemeMode = ShellTheme.effectiveMode
        if (root.startupRouteRequested) {
            root.startupRouteApplied = root.openSettingsRoute(
                root.startupRouteDestination, root.startupRouteAnchor
            );
        }
    }

    Connections {
        target: ShellTheme

        function onEffectiveModeChanged() {
            const previousMode = root.lastEffectiveThemeMode;
            root.lastEffectiveThemeMode = ShellTheme.effectiveMode;
            if (previousMode.length === 0
                    || previousMode === ShellTheme.effectiveMode) {
                return;
            }
            themeTransitionVeil.color = ShellTheme.colorFor(
                previousMode, "canvas"
            );
            themeTransitionVeil.opacity = 1;
            themeTransitionReveal.restart();
        }
    }

    Connections {
        target: ConfigClient

        function onOperationFailed(name, message) {
            if (!root.shellAppearanceRequestPending)
                return;
            root.shellAppearanceRequestError = message.length > 0
                ? message : name;
        }

        function onBusyChanged() {
            if (root.shellAppearanceRequestPending && !ConfigClient.busy)
                root.shellAppearanceRequestPending = false;
        }
    }

    ShellRuntimeStatus {
        id: shellRuntimeStatus

        active: root.visible
    }

    KeyboardLayoutsDialog {
        id: keyboardLayouts

        allValues: CompositorClient.allValues
        writable: CompositorClient.available && CompositorClient.writable && CompositorClient.allOptionsAvailable
            && CompositorClient.managementState === "managed" && hyprlandCatalogPage.revisionTokenValid
            && CompositorClient.displayConfirmationState === "idle"
        busy: CompositorClient.busy || root.sharedCompositorMutationBusy
        pendingInput: root.inputDraftNavigationState !== "clean"
        pendingCategory: hyprlandCatalogPage.inputDraftPending
        errorMessage: hyprlandCatalogPage.errorMessage
        applied: CompositorClient.applyState === "current" || CompositorClient.desiredStaged
        onSaveRequested: values => CompositorClient.saveOptions(values)
        onAdvancedRequested: {
            root.openHyprlandCatalogRoute("catalog-input-defaults");
            hyprlandCatalogPage.tierFilter = "all";
            hyprlandCatalogPage.searchText = "input:kb_";
        }
    }

    ShellServicesDialog {
        id: desktopServicesDialog

        parent: Overlay.overlay
        services: shellHealthWarning.serviceDetails
        controlsAvailable: CoordinatorClient.available && CoordinatorClient.componentControlsSupported
            && (!shellRuntimeStatus.available || shellRuntimeStatus.targetState === "active")
        busy: CoordinatorClient.busy
        controllingUnit: CoordinatorClient.controllingUnit
        statusText: root.desktopStatusText
        errorUnit: CoordinatorClient.lastErrorUnit
        errorMessage: CoordinatorClient.lastErrorMessage
        onControlRequested: (unitName, action) => CoordinatorClient.controlComponent(unitName, action)
    }

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: root.sidebarWidth
            color: root.palette.base

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 14
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 6
                    Layout.rightMargin: 6
                    Layout.topMargin: 4
                    spacing: 10

                    Rectangle {
                        Layout.preferredWidth: 34
                        Layout.preferredHeight: 34
                        radius: 11
                        color: root.palette.highlight

                        Label {
                            anchors.centerIn: parent
                            text: "H"
                            color: root.palette.highlightedText
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                            Accessible.ignored: true
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Settings")
                        color: root.palette.text
                        font.pixelSize: 18
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }
                }

                Label {
                    Layout.fillWidth: true
                    Layout.leftMargin: 10
                    text: qsTr("Desktop")
                    color: root.palette.placeholderText
                    font.pixelSize: 12
                    font.weight: Font.Medium
                }

                ScrollView {
                    id: sidebarNavigationScroll

                    objectName: "sidebarNavigationScroll"
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    contentWidth: availableWidth
                    clip: true
                    ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                    ColumnLayout {
                        width: sidebarNavigationScroll.availableWidth
                        spacing: 8

                        ShellItemDelegate {
                            id: barNavigationItem

                            objectName: "barNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "bar"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Bar settings")
                            Accessible.checked: checked

                            onClicked: root.currentPage = "bar"

                            background: NavigationBackground { control: barNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors {
                                            left: parent.left
                                            right: parent.right
                                            top: parent.top
                                            topMargin: 3
                                        }

                                        height: 7
                                        radius: 3
                                        color: root.palette.text
                                    }

                                    Rectangle {
                                        anchors {
                                            left: parent.left
                                            right: parent.right
                                            bottom: parent.bottom
                                        }

                                        height: 8
                                        radius: 3
                                        color: root.palette.mid
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Bar")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: barNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        Repeater {
                            id: layoutNavigation
                            model: ["dock", "frame", "notifications", "audio", "network", "bluetooth", "screen-sharing", "authentication", "power"]
                            delegate: ShellItemDelegate {
                                id: layoutItem
                                required property string modelData
                                objectName: modelData + "NavigationItem"
                                Layout.fillWidth: true
                                Layout.preferredHeight: 44
                                Layout.minimumHeight: 44
                                checkable: true
                                checked: root.currentPage === modelData
                                autoExclusive: true
                                focusPolicy: Qt.StrongFocus
                                leftPadding: 18
                                rightPadding: 12
                                Accessible.role: Accessible.PageTab
                                readonly property string pageTitle: modelData === "power" ? qsTr("Power")
                                    : modelData === "network" ? qsTr("Network")
                                    : modelData === "bluetooth" ? qsTr("Bluetooth")
                                    : modelData === "screen-sharing" ? qsTr("Screen sharing")
                                    : modelData === "authentication" ? qsTr("Authentication")
                                    : modelData === "audio" ? qsTr("Audio")
                                    : modelData === "notifications" ? qsTr("Notifications")
                                    : modelData === "frame" ? qsTr("Frame") : qsTr("Dock")
                                Accessible.name: qsTr("%1 settings").arg(pageTitle)
                                Accessible.checked: checked
                                onClicked: root.currentPage = modelData
                                background: NavigationBackground { control: layoutItem }
                                contentItem: RowLayout {
                                    spacing: 11
                                    Item {
                                        Layout.preferredWidth: 22
                                        Layout.preferredHeight: 22
                                        SpeakerIcon {
                                            anchors.centerIn: parent
                                            visible: layoutItem.modelData === "audio"
                                            volume: 80
                                            muted: false
                                            ink: root.palette.text
                                        }
                                        PowerIcon {
                                            anchors.centerIn: parent
                                            visible: layoutItem.modelData === "power"
                                        }
                                        NetworkIcon {
                                            anchors.centerIn: parent
                                            visible: layoutItem.modelData === "network"
                                            kind: "wifi"
                                            strength: 100
                                        }
                                        BluetoothIcon {
                                            anchors.centerIn: parent
                                            visible: layoutItem.modelData === "bluetooth"
                                        }
                                        Item {
                                            visible: layoutItem.modelData === "authentication"
                                            anchors.centerIn: parent
                                            width: 20
                                            height: 10
                                            Rectangle {
                                                width: 10
                                                height: 10
                                                radius: 5
                                                color: "transparent"
                                                border.width: 2
                                                border.color: root.palette.text
                                            }
                                            Rectangle {
                                                x: 10
                                                y: 4
                                                width: 10
                                                height: 2
                                                color: root.palette.text
                                                Rectangle {
                                                    anchors.right: parent.right
                                                    width: 2
                                                    height: 5
                                                    color: root.palette.text
                                                }
                                            }
                                        }
                                        Rectangle {
                                            visible: !["audio", "network", "bluetooth", "authentication", "power"].includes(layoutItem.modelData)
                                            anchors.centerIn: parent
                                            width: 22
                                            height: 16
                                            radius: 3
                                            color: "transparent"
                                            border.color: root.palette.text
                                            border.width: layoutItem.modelData === "frame" ? 2 : 1
                                            Label {
                                                visible: layoutItem.modelData === "screen-sharing"
                                                anchors.centerIn: parent
                                                text: "↑"
                                                color: root.palette.text
                                                font.pixelSize: 14
                                                font.weight: Font.DemiBold
                                                Accessible.ignored: true
                                            }
                                            Rectangle {
                                                visible: layoutItem.modelData === "notifications"
                                                anchors.top: parent.top
                                                anchors.right: parent.right
                                                anchors.margins: -2
                                                width: 7
                                                height: 7
                                                radius: 4
                                                color: root.palette.highlight
                                            }
                                            Rectangle {
                                                anchors.horizontalCenter: parent.horizontalCenter
                                                anchors.bottom: parent.bottom
                                                anchors.bottomMargin: 3
                                                visible: layoutItem.modelData === "dock"
                                                width: 10
                                                height: 3
                                                radius: 1
                                                color: root.palette.text
                                            }
                                        }
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: layoutItem.pageTitle
                                        color: root.palette.text
                                        font.pixelSize: 14
                                        font.weight: layoutItem.checked ? Font.DemiBold : Font.Normal
                                        elide: Text.ElideRight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: timeNavigationItem
                            objectName: "timeNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "time"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Time settings")
                            Accessible.checked: checked
                            onClicked: root.currentPage = "time"
                            background: NavigationBackground { control: timeNavigationItem }
                            contentItem: RowLayout {
                                spacing: 11
                                Rectangle {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    color: "transparent"
                                    radius: 11
                                    border.width: 2
                                    border.color: root.palette.text
                                    Rectangle { x: 10; y: 4; width: 2; height: 8; radius: 1; color: root.palette.text }
                                    Rectangle { x: 10; y: 10; width: 6; height: 2; radius: 1; color: root.palette.text }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Time")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: timeNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: lockLoginNavigationItem
                            objectName: "lockLoginNavigationItem"
                            Layout.fillWidth: true
                            Layout.minimumHeight: 44
                            Layout.preferredHeight: 44
                            checkable: true
                            checked: root.currentPage === "lock-login"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Lock & Login settings")
                            Accessible.checked: checked
                            Accessible.description: root.lockLoginDraftNavigationState === "conflict"
                                ? qsTr("Preserved lock or login preferences conflict with newer saved settings.")
                                : root.lockLoginDraftNavigationState === "dirty" ? qsTr("Lock or login preferences have unsaved changes.") : ""
                            onClicked: root.currentPage = "lock-login"
                            background: NavigationBackground { control: lockLoginNavigationItem }
                            contentItem: RowLayout {
                                spacing: 11
                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    Rectangle { x: 6; y: 0; width: 10; height: 15; radius: 5; color: "transparent"; border.width: 2; border.color: ShellTheme.onSurface }
                                    Rectangle { x: 2; y: 9; width: 18; height: 13; radius: 3; color: ShellTheme.onSurface }
                                    Rectangle { x: 10; y: 13; width: 2; height: 5; radius: 1; color: ShellTheme.card }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Lock & Login")
                                    font.pixelSize: 14
                                    font.weight: lockLoginNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    color: ShellTheme.onSurface
                                    elide: Text.ElideRight
                                }
                                Rectangle {
                                    visible: root.lockLoginDraftNavigationState !== "clean"
                                    Layout.preferredWidth: 7; Layout.preferredHeight: 7; radius: 4
                                    color: root.lockLoginDraftNavigationState === "conflict" ? ShellTheme.error : ShellTheme.primary
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: onlineAccountsNavigationItem
                            objectName: "onlineAccountsNavigationItem"
                            Layout.fillWidth: true
                            Layout.minimumHeight: 44
                            Layout.preferredHeight: 44
                            checkable: true
                            checked: root.currentPage === "online-accounts"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Online Accounts settings")
                            Accessible.checked: checked
                            onClicked: root.currentPage = "online-accounts"
                            background: NavigationBackground { control: onlineAccountsNavigationItem }
                            contentItem: RowLayout {
                                spacing: 11
                                Item {
                                    Layout.preferredWidth: 22; Layout.preferredHeight: 22
                                    Rectangle { x: 7; y: 1; width: 8; height: 8; radius: 4; color: ShellTheme.onSurface }
                                    Rectangle { x: 2; y: 12; width: 18; height: 10; radius: 5; color: ShellTheme.onSurface }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Online Accounts")
                                    color: ShellTheme.onSurface
                                    font.pixelSize: 14
                                    font.weight: onlineAccountsNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: launcherNavigationItem

                            objectName: "launcherNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "launcher"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Searchd settings")
                            Accessible.description: root.launcherDraftNavigationState === "conflict" ? qsTr("Searchd Favorites has a preserved draft that conflicts with a newer saved list.") : root.launcherDraftNavigationState === "dirty" ? qsTr("Searchd Favorites has unsaved changes.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "launcher"

                            background: NavigationBackground { control: launcherNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 7
                                        color: launcherNavigationItem.checked ? Qt.rgba(root.palette.highlight.r, root.palette.highlight.g, root.palette.highlight.b, 0.18) : "transparent"
                                        border.width: 1
                                        border.color: launcherNavigationItem.checked ? root.palette.highlight : root.palette.text

                                        Grid {
                                            anchors.centerIn: parent
                                            columns: 2
                                            spacing: 3

                                            Repeater {
                                                model: 4

                                                Rectangle {
                                                    required property int index
                                                    width: 5
                                                    height: 5
                                                    radius: 2
                                                    color: index === 0 && launcherNavigationItem.checked ? root.palette.highlight : root.palette.text
                                                }
                                            }
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    objectName: "searchdNavigationLabel"
                                    text: qsTr("Searchd")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: launcherNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "launcherNavigationBadge"
                                    visible: root.launcherDraftNavigationState !== "clean"
                                    text: root.launcherDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.launcherDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.launcherDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: hyprlandNavigationItem

                            objectName: "hyprlandNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "hyprland" && root.hyprlandSection !== "bindings"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Hyprland settings")
                            Accessible.description: qsTr("All reviewed Hyprland 0.56.2 scalar options and structured configuration editors.")
                            Accessible.checked: checked

                            onClicked: {
                                root.hyprlandSection = "overview";
                                root.currentPage = "hyprland";
                            }

                            background: NavigationBackground { control: hyprlandNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors.fill: parent
                                        radius: 7
                                        color: Qt.rgba(root.palette.highlight.r, root.palette.highlight.g, root.palette.highlight.b, 0.18)
                                        border.width: 1
                                        border.color: root.palette.highlight

                                        Label {
                                            anchors.centerIn: parent
                                            text: "H"
                                            color: root.palette.highlight
                                            font.pixelSize: 12
                                            font.weight: Font.Bold
                                            Accessible.ignored: true
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Hyprland")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: hyprlandNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: wallpaperNavigationItem
                            objectName: "wallpaperNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "wallpaper"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Wallpaper settings")
                            Accessible.checked: checked
                            Accessible.description: root.wallpaperDraftNavigationState === "conflict"
                                ? qsTr("Wallpaper has a preserved draft that conflicts with newer settings.")
                                : root.wallpaperDraftNavigationState === "dirty"
                                    ? qsTr("Wallpaper has unsaved changes.") : ""
                            onClicked: root.currentPage = "wallpaper"
                            background: NavigationBackground { control: wallpaperNavigationItem }
                            contentItem: RowLayout {
                                spacing: 11
                                Rectangle {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 18
                                    radius: 4
                                    color: "transparent"
                                    border.color: wallpaperNavigationItem.checked ? root.palette.highlight : root.palette.text
                                    border.width: 2
                                    Accessible.ignored: true
                                    Rectangle {
                                        x: 5
                                        y: 4
                                        width: 4
                                        height: 4
                                        radius: 2
                                        color: parent.border.color
                                    }
                                    Rectangle {
                                        x: 5
                                        y: 11
                                        width: 12
                                        height: 2
                                        rotation: -16
                                        color: parent.border.color
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Wallpaper")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: wallpaperNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                                Label {
                                    objectName: "wallpaperNavigationBadge"
                                    visible: root.wallpaperDraftNavigationState !== "clean"
                                    text: root.wallpaperDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    color: root.wallpaperDraftNavigationState === "conflict"
                                        ? ShellTheme.error : root.palette.highlight
                                    Accessible.ignored: true
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: appearanceNavigationItem

                            objectName: "appearanceNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "appearance" || root.currentPage === "colors"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Appearance settings")
                            Accessible.description: root.appearanceDraftNavigationState === "conflict" ? qsTr("Appearance has a preserved draft that conflicts with newer saved settings.") : root.appearanceDraftNavigationState === "dirty" ? qsTr("Appearance has unsaved changes to colors, window visuals or animations.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "appearance"

                            background: NavigationBackground { control: appearanceNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 20
                                        height: 16
                                        radius: 5
                                        color: "transparent"
                                        border.width: 2
                                        border.color: root.palette.text

                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: 7
                                            height: 7
                                            radius: 3
                                            color: appearanceNavigationItem.checked ? root.palette.highlight : root.palette.placeholderText
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Appearance")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: appearanceNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "appearanceNavigationBadge"
                                    visible: root.appearanceDraftNavigationState !== "clean"
                                    text: root.appearanceDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.appearanceDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.appearanceDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: inputNavigationItem

                            objectName: "inputNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "input"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Input settings")
                            Accessible.description: root.inputDraftNavigationState === "conflict" ? qsTr("Input has a preserved draft that conflicts with a newer compositor revision.") : root.inputDraftNavigationState === "dirty" ? qsTr("Input has unsaved changes.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "input"

                            background: NavigationBackground { control: inputNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 21
                                        height: 15
                                        radius: 3
                                        color: "transparent"
                                        border.width: 2
                                        border.color: root.palette.text

                                        Row {
                                            anchors {
                                                horizontalCenter: parent.horizontalCenter
                                                top: parent.top
                                                topMargin: 4
                                            }
                                            spacing: 2

                                            Repeater {
                                                model: 4

                                                Rectangle {
                                                    required property int index
                                                    width: 2
                                                    height: 2
                                                    radius: 1
                                                    color: index === 0 && inputNavigationItem.checked ? root.palette.highlight : root.palette.placeholderText
                                                }
                                            }
                                        }

                                        Rectangle {
                                            anchors {
                                                horizontalCenter: parent.horizontalCenter
                                                bottom: parent.bottom
                                                bottomMargin: 3
                                            }
                                            width: 11
                                            height: 2
                                            radius: 1
                                            color: root.palette.placeholderText
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Input")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: inputNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "inputNavigationBadge"
                                    visible: root.inputDraftNavigationState !== "clean"
                                    text: root.inputDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.inputDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.inputDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: displaysNavigationItem

                            objectName: "displaysNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "displays"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Display settings")
                            Accessible.checked: checked

                            onClicked: root.currentPage = "displays"

                            background: NavigationBackground { control: displaysNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors {
                                            left: parent.left
                                            right: parent.right
                                            top: parent.top
                                        }
                                        height: 14
                                        radius: 3
                                        color: root.palette.text
                                        border.color: displaysNavigationItem.checked ? root.palette.highlight : root.palette.mid

                                        Rectangle {
                                            anchors.centerIn: parent
                                            width: parent.width - 5
                                            height: parent.height - 5
                                            radius: 1
                                            color: root.palette.base
                                        }
                                    }

                                    Rectangle {
                                        anchors {
                                            horizontalCenter: parent.horizontalCenter
                                            bottom: parent.bottom
                                        }
                                        width: 11
                                        height: 3
                                        radius: 2
                                        color: root.palette.placeholderText
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Displays")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: displaysNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: windowsNavigationItem

                            objectName: "windowsNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "windows"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Windows and layout settings")
                            Accessible.description: root.windowsDraftNavigationState === "conflict" ? qsTr("Windows & Layout has a preserved draft that conflicts with a newer compositor revision.") : root.windowsDraftNavigationState === "dirty" ? qsTr("Windows & Layout has unsaved changes.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "windows"

                            background: NavigationBackground { control: windowsNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors {
                                            left: parent.left
                                            top: parent.top
                                        }
                                        width: 13
                                        height: 22
                                        radius: 3
                                        color: windowsNavigationItem.checked ? root.palette.highlight : root.palette.text
                                    }

                                    Rectangle {
                                        anchors {
                                            right: parent.right
                                            top: parent.top
                                        }
                                        width: 7
                                        height: 10
                                        radius: 2
                                        color: root.palette.text
                                    }

                                    Rectangle {
                                        anchors {
                                            right: parent.right
                                            bottom: parent.bottom
                                        }
                                        width: 7
                                        height: 10
                                        radius: 2
                                        color: root.palette.placeholderText
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Windows & Layout")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: windowsNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "windowsNavigationBadge"
                                    visible: root.windowsDraftNavigationState !== "clean"
                                    text: root.windowsDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.windowsDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.windowsDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: workspacesNavigationItem

                            objectName: "workspacesNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "workspaces"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Workspace settings")
                            Accessible.description: root.workspacesDraftNavigationState === "conflict" ? qsTr("Workspaces has a preserved draft that conflicts with a newer compositor revision.") : root.workspacesDraftNavigationState === "dirty" ? qsTr("Workspaces has unsaved changes.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "workspaces"

                            background: NavigationBackground { control: workspacesNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Grid {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22
                                    rows: 2
                                    columns: 2
                                    spacing: 3

                                    Repeater {
                                        model: 4

                                        Rectangle {
                                            required property int index
                                            width: 9
                                            height: 9
                                            radius: 3
                                            color: index === 0 && workspacesNavigationItem.checked ? root.palette.highlight : index === 0 ? root.palette.text : root.palette.placeholderText
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Workspaces")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: workspacesNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "workspacesNavigationBadge"
                                    visible: root.workspacesDraftNavigationState !== "clean"
                                    text: root.workspacesDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.workspacesDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.workspacesDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: keyboardShortcutsNavigationItem

                            objectName: "keyboardShortcutsNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "hyprland" && root.hyprlandSection === "bindings"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Shortcut and submap settings")
                            Accessible.description: qsTr("Edits active reviewed Hyprland bindings and modal submaps in the managed Lua configuration.")
                            Accessible.checked: checked

                            onClicked: root.openHyprlandSection("bindings")

                            background: NavigationBackground { control: keyboardShortcutsNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        anchors.centerIn: parent
                                        width: 22
                                        height: 15
                                        radius: 3
                                        color: "transparent"
                                        border.width: 2
                                        border.color: keyboardShortcutsNavigationItem.checked ? root.palette.highlight : root.palette.text

                                        Row {
                                            anchors.centerIn: parent
                                            spacing: 2

                                            Repeater {
                                                model: 4

                                                Rectangle {
                                                    required property int index
                                                    width: index === 3 ? 5 : 3
                                                    height: 3
                                                    radius: 1
                                                    color: root.palette.placeholderText
                                                }
                                            }
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Shortcuts & Submaps")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: keyboardShortcutsNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: rulesNavigationItem

                            objectName: "rulesNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "rules"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Window and Layer Rules settings")
                            Accessible.description: root.rulesDraftNavigationState === "conflict" ? qsTr("Rules has a preserved draft that conflicts with a newer compositor revision.") : root.rulesDraftNavigationState === "dirty" ? qsTr("Rules has unsaved changes.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "rules"

                            background: NavigationBackground { control: rulesNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Column {
                                        anchors.centerIn: parent
                                        spacing: 4

                                        Repeater {
                                            model: 3

                                            Row {
                                                id: rulesIconRow

                                                required property int index
                                                spacing: 3

                                                Rectangle {
                                                    width: 4
                                                    height: 4
                                                    radius: 2
                                                    color: rulesIconRow.index === 0 && rulesNavigationItem.checked ? root.palette.highlight : root.palette.text
                                                }

                                                Rectangle {
                                                    width: 14
                                                    height: 3
                                                    radius: 2
                                                    color: root.palette.placeholderText
                                                }
                                            }
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Rules")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: rulesNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "rulesNavigationBadge"
                                    visible: root.rulesDraftNavigationState !== "clean"
                                    text: root.rulesDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.rulesDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.rulesDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: advancedNavigationItem

                            objectName: "advancedNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "advanced"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Advanced settings")
                            Accessible.description: root.advancedDraftNavigationState === "conflict" ? qsTr("Advanced has a preserved draft that conflicts with a newer compositor revision.") : root.advancedDraftNavigationState === "dirty" ? qsTr("Advanced has unsaved changes.") : ""
                            Accessible.checked: checked

                            onClicked: root.currentPage = "advanced"

                            background: NavigationBackground { control: advancedNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Rectangle {
                                        x: 1
                                        y: 4
                                        width: 20
                                        height: 2
                                        radius: 1
                                        color: root.palette.placeholderText
                                    }

                                    Rectangle {
                                        x: 1
                                        y: 10
                                        width: 20
                                        height: 2
                                        radius: 1
                                        color: root.palette.placeholderText
                                    }

                                    Rectangle {
                                        x: 1
                                        y: 16
                                        width: 20
                                        height: 2
                                        radius: 1
                                        color: root.palette.placeholderText
                                    }

                                    Rectangle {
                                        x: 5
                                        y: 1
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: advancedNavigationItem.checked ? root.palette.highlight : root.palette.text
                                    }

                                    Rectangle {
                                        x: 12
                                        y: 7
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: advancedNavigationItem.checked ? root.palette.highlight : root.palette.text
                                    }

                                    Rectangle {
                                        x: 3
                                        y: 13
                                        width: 8
                                        height: 8
                                        radius: 4
                                        color: advancedNavigationItem.checked ? root.palette.highlight : root.palette.text
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    text: qsTr("Advanced")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: advancedNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }

                                Label {
                                    objectName: "advancedNavigationBadge"
                                    visible: root.advancedDraftNavigationState !== "clean"
                                    text: root.advancedDraftNavigationState === "conflict" ? qsTr("Review") : qsTr("Unsaved")
                                    color: root.advancedDraftNavigationState === "conflict" ? ShellTheme.errorContainerForeground : root.palette.highlightedText
                                    font.pixelSize: 10
                                    font.weight: Font.DemiBold
                                    leftPadding: 6
                                    rightPadding: 6
                                    topPadding: 3
                                    bottomPadding: 3
                                    Accessible.ignored: true

                                    background: Rectangle {
                                        radius: 7
                                        color: root.advancedDraftNavigationState === "conflict" ? ShellTheme.errorContainer : root.palette.highlight
                                    }
                                }
                            }
                        }

                        ShellItemDelegate {
                            id: componentsNavigationItem

                            objectName: "componentsNavigationItem"
                            Layout.fillWidth: true
                            Layout.preferredHeight: 44
                            Layout.minimumHeight: 44
                            checkable: true
                            checked: root.currentPage === "components"
                            autoExclusive: true
                            focusPolicy: Qt.StrongFocus
                            leftPadding: 18
                            rightPadding: 12
                            topPadding: 8
                            bottomPadding: 8
                            Accessible.role: Accessible.PageTab
                            Accessible.name: qsTr("Component settings")
                            Accessible.checked: checked

                            onClicked: root.currentPage = "components"

                            background: NavigationBackground { control: componentsNavigationItem }

                            contentItem: RowLayout {
                                spacing: 11

                                Item {
                                    Layout.preferredWidth: 22
                                    Layout.preferredHeight: 22

                                    Repeater {
                                        model: 4

                                        Rectangle {
                                            required property int index

                                            width: 8
                                            height: 8
                                            x: (index % 2) * 12
                                            y: Math.floor(index / 2) * 12
                                            radius: 2
                                            color: index === 0 ? root.palette.highlight : root.palette.text
                                        }
                                    }
                                }

                                Label {
                                    Layout.fillWidth: true
                                    text: qsTr("Components")
                                    color: root.palette.text
                                    font.pixelSize: 14
                                    font.weight: componentsNavigationItem.checked ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                }

                ShellButton {
                    id: desktopStatusButton

                    objectName: "desktopStatusButton"
                    Layout.fillWidth: true
                    Layout.preferredHeight: 48
                    leftPadding: 14
                    rightPadding: 14
                    hoverEnabled: true
                    Accessible.name: qsTr("Desktop services")
                    Accessible.description: root.desktopStatusText
                    onClicked: desktopServicesDialog.open()

                    background: Rectangle {
                        radius: ControlMetrics.fieldRadius
                        color: desktopStatusButton.hovered ? ShellTheme.surfaceHover
                            : Qt.rgba(root.palette.text.r, root.palette.text.g, root.palette.text.b, 0.04)
                        border.color: desktopStatusButton.activeFocus || (ControlMetrics.precise && desktopStatusButton.hovered)
                            ? root.palette.highlight : root.palette.mid
                    }

                    contentItem: RowLayout {
                        spacing: 9

                        Rectangle {
                            Layout.preferredWidth: 9
                            Layout.preferredHeight: 9
                            radius: width / 2
                            color: root.desktopStatusColor
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.desktopStatusText
                            color: root.palette.placeholderText
                            font.pixelSize: 12
                            elide: Text.ElideRight
                        }

                        Label {
                            text: "›"
                            color: root.palette.placeholderText
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 1
            color: root.palette.mid
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            spacing: 0

            Item {
                Layout.fillWidth: true
                Layout.preferredHeight: shellHealthWarning.warningVisible ? shellHealthWarning.implicitHeight + 48 : 0
                visible: shellHealthWarning.warningVisible

                ShellHealthWarning {
                    id: shellHealthWarning

                    anchors {
                        top: parent.top
                        topMargin: 28
                        horizontalCenter: parent.horizontalCenter
                    }
                    width: Math.max(0, Math.min(parent.width - 48, 980))
                    coordinatorAvailable: CoordinatorClient.available
                    coordinatorHealthy: CoordinatorClient.healthy
                    coordinatorFailedUnits: CoordinatorClient.failedUnits
                    coordinatorComponentStates: CoordinatorClient.componentStates
                    restartBusy: CoordinatorClient.busy
                    restartingUnit: CoordinatorClient.restartingUnit
                    restartErrorUnit: CoordinatorClient.lastErrorUnit
                    restartError: CoordinatorClient.lastErrorName.endsWith(".ControlFailed")
                        ? "" : CoordinatorClient.lastErrorMessage
                    fallbackActive: shellRuntimeStatus.active
                    fallbackAvailable: shellRuntimeStatus.available
                    fallbackBusy: shellRuntimeStatus.busy
                    targetState: shellRuntimeStatus.targetState
                    coordinatorState: shellRuntimeStatus.coordinatorState
                    configurationState: shellRuntimeStatus.configurationState
                    componentManagerState: shellRuntimeStatus.componentManagerState
                    compositorState: shellRuntimeStatus.compositorState
                    searchState: shellRuntimeStatus.searchState
                    colorState: shellRuntimeStatus.colorState
                    barState: shellRuntimeStatus.barState
                    dockState: shellRuntimeStatus.dockState
                    trayState: shellRuntimeStatus.trayState
                    audioState: shellRuntimeStatus.audioState
                    dockEnabled: ConfigClient.dockSupported && ConfigClient.dockEnabled
                    launcherState: shellRuntimeStatus.launcherState
                    surfaceState: shellRuntimeStatus.surfaceState

                    onRestartRequested: unitName => {
                        CoordinatorClient.restartComponent(unitName);
                    }
                }
            }

            StackLayout {
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.fillHeight: true
                currentIndex: root.currentPage === "launcher" ? 1 : root.currentPage === "appearance" ? 2 : root.currentPage === "input" ? 3 : root.currentPage === "displays" ? 4 : root.currentPage === "windows" ? 5 : root.currentPage === "workspaces" ? 6 : root.currentPage === "keyboard-shortcuts" ? 7 : root.currentPage === "rules" ? 8 : root.currentPage === "advanced" ? 9 : root.currentPage === "components" ? 10 : root.currentPage === "hyprland" ? 11 : root.currentPage === "wallpaper" ? 12 : root.currentPage === "colors" ? 13 : root.currentPage === "time" ? 14 : root.currentPage === "lock-login" ? 15 : root.currentPage === "online-accounts" ? 16 : (root.currentPage === "dock" || root.currentPage === "frame") ? 17 : root.currentPage === "notifications" ? 18 : root.currentPage === "audio" ? 19 : root.currentPage === "network" ? 20 : root.currentPage === "power" ? 21 : root.currentPage === "bluetooth" ? 22 : root.currentPage === "screen-sharing" ? 23 : root.currentPage === "authentication" ? 24 : 0

                BarSettingsPage {
                    id: barPage

                    widgetSnapshot: ComponentConfigClient.snapshot
                    widgetCatalog: ComponentManagerClient.components
                    trayPreferences: ConfigClient.trayPreferences
                    trayPreferencesSupported: ConfigClient.trayPreferencesSupported
                    trayErrorText: ConfigClient.lastErrorOperation === "tray-preferences"
                        ? ConfigClient.lastErrorMessage : ""
                    onTrayAppearanceRequested: (limit, spacing, expansion, tint, strength) =>
                        ConfigClient.setTrayAppearance(limit, spacing, expansion, tint, strength)
                    onTrayOrganizationRequested: (order, hidden, expectedOrder, expectedHidden) =>
                        ConfigClient.setTrayOrganization(order, hidden, expectedOrder, expectedHidden)
                    onTrayResetRequested: ConfigClient.resetTrayPreferences()
                    onWidgetOrderSaveRequested: snapshot => ComponentConfigClient.replaceSnapshot(snapshot)
                    onBluetoothSettingsRequested: root.currentPage = "bluetooth"
                    connectedInputDevices: CompositorClient.inputDeviceDiscoveryAvailable
                        && CompositorClient.inputDevicesObservedAtMs > 0 ? CompositorClient.connectedInputDevices : null
                    inputDeviceDiscoveryBusy: CompositorClient.inputDeviceDiscoveryBusy
                    keyboardRefreshAvailable: CompositorClient.available && !CompositorClient.busy
                    onRefreshConnectedInputDevicesRequested: CompositorClient.refreshConnectedInputDevices()
                    onKeyboardProfilesRequested: root.openHyprlandSection("devices")
                    onPowerSettingsRequested: instanceId => {
                        root.powerInstanceId = instanceId;
                        root.currentPage = "power";
                    }

                    connectedFrameEnabled: ConfigClient.connectedFrameEnabled
                    railThickness: ConfigClient.frameRailThickness
                    innerRadius: ConfigClient.frameInnerRadius
                    dockVisible: root.previewDockVisible
                    dockPins: root.dockPins
                    dockIconSize: ConfigClient.dockIconSize
                    dockItemSpacing: ConfigClient.dockItemSpacing
                    dockEnabled: ConfigClient.dockEnabled
                    previewAnimationsEnabled: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
                    barAttachmentMode: ConfigClient.barAttachmentMode
                    barAttachmentModeSupported: ConfigClient.barAttachmentModeSupported
                    connectedFrameOutput: ConfigClient.connectedFrameOutput
                    standaloneBarOutput: ConfigClient.standaloneBarOutput
                    standaloneDockOutput: ConfigClient.standaloneDockOutput
                    standaloneDockEdge: ConfigClient.standaloneDockEdge
                    standaloneBarEdge: ConfigClient.standaloneBarEdge
                    standaloneBarVisibilityMode: ConfigClient.standaloneBarVisibilityMode
                    standaloneBarVisibilityModeSupported: ConfigClient.standaloneBarVisibilityModeSupported
                    standaloneBarAutoHideSupported: ConfigClient.standaloneBarAutoHideSupported
                    standaloneBarVisibilityModeError: ConfigClient.lastErrorOperation === "standalone-bar-visibility-mode"
                        ? ConfigClient.lastErrorMessage : ""
                    onStandaloneBarVisibilityModeRequested: mode => ConfigClient.setStandaloneBarVisibilityMode(mode)
                    connectedFrameBarEdge: ConfigClient.connectedFrameBarEdge
                    connectedFrameDockEdge: ConfigClient.connectedFrameDockEdge
                    dockVisibilityMode: ConfigClient.dockVisibilityMode
                    standaloneBarOutputSupported: ConfigClient.standaloneBarOutputSupported
                    standaloneBarEdgeSupported: ConfigClient.standaloneBarEdgeSupported
                    standaloneBarConflicts: root.placementConflicts("bar", false, ConfigClient.revisionToken)
                    onStandaloneBarEdgeRequested: edge => ConfigClient.setStandaloneBarEdge(edge)
                    onStandaloneBarOutputRequested: output => ConfigClient.setStandaloneBarOutput(output)
                    barHeight: ConfigClient.barHeight
                    minimumBarHeight: ConfigClient.minimumBarHeight
                    maximumBarHeight: ConfigClient.maximumBarHeight
                    defaultBarHeight: ConfigClient.defaultBarHeight
                    shellBorderEnabled: ConfigClient.shellBorderEnabled
                    shellBorderWidth: ConfigClient.shellBorderWidth
                    shellBorderRadius: ConfigClient.shellBorderRadius
                    syncHyprlandWindowBorders: ConfigClient.syncHyprlandWindowBorders
                    shellInnerSpacing: ConfigClient.shellInnerSpacing
                    shellOuterSpacing: ConfigClient.shellOuterSpacing
                    syncHyprlandWindowSpacing: ConfigClient.syncHyprlandWindowSpacing
                    workspaceShowIdentifiers: root.workspaceInstanceState.showIdentifiers
                    workspaceShowNames: root.workspaceInstanceState.showNames
                    workspaceShowApplications: root.workspaceInstanceState.showApplications
                    workspaceMaximumApplications: root.workspaceInstanceState.maximumApplications
                    workspaceOccupiedOnly: root.workspaceInstanceState.occupiedOnly
                    workspaceScrollMode: root.workspaceInstanceState.scrollMode
                    workspaceFeatureAvailable: root.workspaceNaturalSettingsAvailable(root.workspaceComponentState)
                    workspaceFeatureEnabled: root.workspaceComponentState.desiredEnabled
                    workspacePreviewEnabled: root.workspaceComponentState.previewEnabled
                    timeShowSeconds: ConfigClient.timeShowSeconds
                    fallbackClockVisible: root.clockPreviewEnabled
                    coreServiceAvailable: ConfigClient.available
                    coreBusy: ConfigClient.busy
                    coreErrorText: ConfigClient.lastErrorMessage
                    coreRecoveryState: ConfigClient.recoveryState
                    componentServiceAvailable: ComponentConfigClient.available
                    componentCatalogAvailable: ComponentConfigClient.catalogAvailable && ComponentManagerClient.available && ComponentConfigClient.catalogDigest === ComponentManagerClient.catalogDigest
                    componentWritable: ["normal", "recovered", "defaulted"].includes(ComponentConfigClient.loadState)
                    workspaceInstanceAvailable: root.workspaceComponentState.available
                    componentBusy: ComponentConfigClient.busy || ComponentManagerClient.busy
                    componentErrorText: ComponentConfigClient.lastErrorComponentId.length === 0 ? ComponentConfigClient.lastErrorMessage : ""
                    componentRecoveryState: ComponentConfigClient.loadState
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onBarAttachmentModeRequested: mode => ConfigClient.setBarAttachmentMode(mode)
                    onResetBarAttachmentModeRequested: ConfigClient.resetBarAttachmentMode()
                    onBarHeightRequested: height => ConfigClient.setBarHeight(height)
                    onResetBarHeightRequested: ConfigClient.resetBarHeight()
                    onSharedBorderRequested: (enabled, width, radius, syncHyprlandWindowBorders) => ConfigClient.setSharedBorder(enabled, width, radius, syncHyprlandWindowBorders)
                    onResetSharedBorderRequested: ConfigClient.resetSharedBorder()
                    onSharedSpacingRequested: (innerSpacing, outerSpacing, syncHyprlandWindowSpacing) => ConfigClient.setSharedSpacing(innerSpacing, outerSpacing, syncHyprlandWindowSpacing)
                    onResetSharedSpacingRequested: ConfigClient.resetSharedSpacing()
                    onWorkspaceSwitcherRequested: (showIdentifiers, showNames, showApplications, maximumApplications, occupiedOnly, scrollMode) => root.replaceWorkspaceSettings(showIdentifiers, showNames, showApplications, maximumApplications, occupiedOnly, scrollMode)
                    onResetWorkspaceSwitcherRequested: root.resetWorkspaceSettings()
                }

                LauncherSettingsPage {
                    id: launcherPage

                    objectName: "launcherPage"
                    favoriteDesktopIds: ConfigClient.launcherFavoriteDesktopIds
                    applicationModel: LauncherController.applicationModel
                    catalogStatus: LauncherController.catalogStatus
                    shellBorderEnabled: ConfigClient.shellBorderEnabled
                    shellBorderWidth: ConfigClient.shellBorderWidth
                    searchDefaultSurfaceMode:
                        ConfigClient.searchDefaultSurfaceMode
                    searchApplicationResultsEnabled:
                        ConfigClient.searchApplicationResultsEnabled
                    searchWebResultsEnabled:
                        ConfigClient.searchWebResultsEnabled
                    searchWebEngine: ConfigClient.searchWebEngine
                    searchFilesystemEnabled:
                        ConfigClient.searchFilesystemEnabled
                    searchFilesystemRoots:
                        ConfigClient.searchFilesystemRoots
                    searchFilesystemIncludeHidden:
                        ConfigClient.searchFilesystemIncludeHidden
                    searchFilesystemFollowSymlinks:
                        ConfigClient.searchFilesystemFollowSymlinks
                    searchFilesystemIncludeNestedMounts:
                        ConfigClient.searchFilesystemIncludeNestedMounts
                    searchFilesystemAllowRemoteFilesystems:
                        ConfigClient.searchFilesystemAllowRemoteFilesystems
                    searchFilesystemSearchTextAndMarkupContents:
                        ConfigClient.searchFilesystemSearchTextAndMarkupContents
                    searchFilesystemSearchSourceCodeContents:
                        ConfigClient.searchFilesystemSearchSourceCodeContents
                    searchFilesystemSearchDocumentContents:
                        ConfigClient.searchFilesystemSearchDocumentContents
                    searchFilesystemSearchDocumentProperties:
                        ConfigClient.searchFilesystemSearchDocumentProperties
                    searchFilesystemSearchMediaMetadata:
                        ConfigClient.searchFilesystemSearchMediaMetadata
                    searchFilesystemSearchEmbeddedGpsLocation:
                        ConfigClient.searchFilesystemSearchEmbeddedGpsLocation
                    searchFilesystemSearchUserExtendedAttributes:
                        ConfigClient.searchFilesystemSearchUserExtendedAttributes
                    searchFilesystemMaximumExtractedInputSizeMiB:
                        ConfigClient.searchFilesystemMaximumExtractedInputSizeMiB
                    searchFilesystemShowMatchedExcerpts:
                        ConfigClient.searchFilesystemShowMatchedExcerpts
                    searchFilesystemStatus:
                        SearchdController.filesystemStatus
                    searchFilesystemErrorCode:
                        SearchdController.filesystemErrorCode
                    searchFilesystemConfigRevision:
                        SearchdController.filesystemConfigRevisionToken
                    searchConfigurationRevisionToken: ConfigClient.revisionToken
                    searchFilesystemGeneration:
                        SearchdController.filesystemGeneration
                    searchFilesystemIndexedFiles:
                        SearchdController.filesystemIndexedFiles
                    searchFilesystemIndexedFolders:
                        SearchdController.filesystemIndexedFolders
                    searchFilesystemIndexedContentFiles:
                        SearchdController.filesystemIndexedContentFiles
                    searchFilesystemIndexedMetadataFiles:
                        SearchdController.filesystemIndexedMetadataFiles
                    searchFilesystemIndexSizeBytes:
                        SearchdController.filesystemIndexSizeBytes
                    searchFilesystemLastSuccessMilliseconds:
                        SearchdController.filesystemLastSuccessMilliseconds
                    searchFilesystemSkippedCounts:
                        SearchdController.filesystemSkippedCounts
                    searchFilesystemRootHealth:
                        SearchdController.filesystemRootHealth
                    searchFilesystemResultsEnabled:
                        SearchdController.filesystemResultsEnabled
                    searchFilesystemMaintenancePending:
                        SearchdController.filesystemMaintenancePending
                    searchFilesystemMaintenanceAction:
                        SearchdController.filesystemMaintenanceAction
                    searchFilesystemMaintenanceStatus:
                        SearchdController.filesystemMaintenanceStatus
                    searchFilesystemMaintenanceErrorText:
                        SearchdController.filesystemMaintenanceErrorText
                    catalogGeneration: LauncherController.catalogGeneration
                    catalogErrorCode: LauncherController.catalogErrorCode
                    catalogFilterText: LauncherController.filterText
                    queryPending: LauncherController.queryPending
                    queryErrorText: LauncherController.queryErrorText
                    refreshPending: LauncherController.refreshPending
                    configAvailable: ConfigClient.available
                    operationBusy: ConfigClient.busy
                    surfaceOpenAvailable:
                        SearchdSurfaceController.available
                    surfaceOpenBusy: SearchdSurfaceController.busy
                    surfaceOpenPendingMode:
                        SearchdSurfaceController.pendingSurfaceMode
                    surfaceOpenErrorText:
                        SearchdSurfaceController.errorText
                    operationErrorText: ConfigClient.lastErrorOperation === "launcher-favorites" ? ConfigClient.lastErrorMessage : ""
                    experienceOperationErrorText:
                        ConfigClient.lastErrorOperation === "search-experience"
                        ? ConfigClient.lastErrorMessage : ""
                    filesystemOperationErrorText:
                        ConfigClient.lastErrorOperation === "search-filesystem"
                        ? ConfigClient.lastErrorMessage : ""
                    filesystemIndexingOperationErrorText:
                        ConfigClient.lastErrorOperation
                            === "search-filesystem-indexing"
                        ? ConfigClient.lastErrorMessage : ""
                    active: root.currentPage === "launcher"
                    catalogSession: active ? "launcher" : root.currentPage === "dock" ? "dock" : ""
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onSessionBeginRequested: {
                        LauncherController.selectCategory("all");
                        LauncherController.requestFilter("");
                        LauncherController.beginSession();
                    }
                    onSessionEndRequested: LauncherController.endSession()
                    onFilterRequested: filterText => LauncherController.requestFilter(filterText)
                    onCatalogRefreshRequested: LauncherController.refreshCatalog()
                    onSaveRequested: favoriteDesktopIds => ConfigClient.setLauncherFavoriteDesktopIds(favoriteDesktopIds)
                    onResetRequested: ConfigClient.resetLauncherFavoriteDesktopIds()
                    onSearchExperienceRequested: (defaultSurfaceMode,
                            applicationResultsEnabled, webResultsEnabled,
                            webEngine) => ConfigClient.setSearchExperience(
                                defaultSurfaceMode,
                                applicationResultsEnabled,
                                webResultsEnabled, webEngine
                            )
                    onResetSearchExperienceRequested:
                        ConfigClient.resetSearchExperience()
                    onOpenFullLauncherRequested:
                        SearchdSurfaceController.openFullLauncher()
                    onOpenSearchBarRequested:
                        SearchdSurfaceController.openSearchBar()
                    onSearchFilesystemRequested: (enabled, roots,
                            includeHidden, followSymlinks,
                            includeNestedMounts,
                            allowRemoteFilesystems) =>
                        ConfigClient.setSearchFilesystem(enabled, roots,
                            includeHidden, followSymlinks,
                            includeNestedMounts,
                            allowRemoteFilesystems)
                    onSearchFilesystemIndexingRequested: (
                            searchTextAndMarkupContents,
                            searchSourceCodeContents,
                            searchDocumentContents,
                            searchDocumentProperties,
                            searchMediaMetadata,
                            searchEmbeddedGpsLocation,
                            searchUserExtendedAttributes,
                            maximumExtractedInputSizeMiB,
                            showMatchedExcerpts) =>
                        ConfigClient.setSearchFilesystemIndexing(
                            searchTextAndMarkupContents,
                            searchSourceCodeContents,
                            searchDocumentContents,
                            searchDocumentProperties,
                            searchMediaMetadata,
                            searchEmbeddedGpsLocation,
                            searchUserExtendedAttributes,
                            maximumExtractedInputSizeMiB,
                            showMatchedExcerpts)
                    onResetSearchFilesystemRequested:
                        ConfigClient.resetSearchFilesystem()
                    onRetrySearchFilesystemIndexRequested:
                        SearchdController.retryProvider("files")
                    onRescanSearchFilesystemIndexRequested:
                        SearchdController.rescanFilesystemIndex()
                    onRebuildSearchFilesystemIndexRequested:
                        SearchdController.rebuildFilesystemIndex()
                    onDeleteSearchFilesystemIndexRequested:
                        SearchdController.deleteFilesystemIndex()
                    onSharedBorderSettingsRequested:
                        root.openSharedBorderSettings()
                }

                AppearancePage {
                    id: appearancePage
                    identityConfiguration: ConfigClient

                    onColorsRequested: root.currentPage = "colors"

                    objectName: "appearancePage"
                    shellAppearanceMode: ConfigClient.appearanceMode
                    shellEffectiveAppearanceMode: ShellTheme.effectiveMode
                    shellAppearanceServiceAvailable: ConfigClient.available
                    shellAppearanceBusy: ConfigClient.busy
                        || root.shellAppearanceRequestPending
                    shellAppearanceError: root.shellAppearanceRequestError
                    shellAppearanceAutomationError:
                        ["appearance-automation", "location"].includes(
                            ConfigClient.lastErrorOperation)
                        ? ConfigClient.lastErrorMessage : ""
                    nightLightSettingsError:
                        ["night-light", "location"].includes(
                            ConfigClient.lastErrorOperation)
                        ? ConfigClient.lastErrorMessage : ""
                    shellAppearanceAutomationSource:
                        ConfigClient.appearanceAutomationSource
                    shellAppearanceScheduleMode:
                        ConfigClient.appearanceScheduleMode
                    shellAppearanceDarkStartMinute:
                        ConfigClient.appearanceDarkStartMinute
                    shellAppearanceLightStartMinute:
                        ConfigClient.appearanceLightStartMinute
                    shellAppearanceLocationSource:
                        ConfigClient.appearanceLocationSource
                    shellAppearanceHasLocation:
                        ConfigClient.appearanceHasLocation
                    shellAppearanceLatitude:
                        ConfigClient.appearanceLatitude
                    shellAppearanceLongitude:
                        ConfigClient.appearanceLongitude
                    shellAppearanceNextTransition:
                        ConfigClient.appearanceNextTransition
                    shellAppearanceSunrise: ConfigClient.appearanceSunrise
                    shellAppearanceSunset: ConfigClient.appearanceSunset
                    shellAppearanceAutomationStatus:
                        ConfigClient.appearanceAutomationStatus
                    nightLightRoutineSupported: ConfigClient.nightLightRoutineSupported
                    nightLightTwilight: ConfigClient.nightLightTwilight
                    nightLightBrightness: ConfigClient.nightLightBrightness
                    nightLightCurrentBrightness: ConfigClient.nightLightCurrentBrightness
                    nightLightOverride: ConfigClient.nightLightOverride
                    onSunsetRoutineRequested: ConfigClient.applySunsetRoutine()
                    onNightLightDimmingRequested: percent => ConfigClient.setNightLightDimming(percent)
                    onNightLightTwilightRequested: active => ConfigClient.setNightLightTwilight(active)
                    onNightLightResumeRequested: ConfigClient.setNightLightOverride("auto")
                    onNightLightResetRequested: ConfigClient.resetNightLightSettings()
                    nightLightEnabled: ConfigClient.nightLightEnabled
                    nightLightAutomatic: ConfigClient.nightLightAutomatic
                    nightLightScheduleMode:
                        ConfigClient.nightLightScheduleMode
                    nightLightDarkStartMinute:
                        ConfigClient.nightLightDarkStartMinute
                    nightLightLightStartMinute:
                        ConfigClient.nightLightLightStartMinute
                    nightLightLocationSource:
                        ConfigClient.nightLightLocationSource
                    nightLightHasLocation:
                        ConfigClient.nightLightHasLocation
                    nightLightLatitude: ConfigClient.nightLightLatitude
                    nightLightLongitude: ConfigClient.nightLightLongitude
                    nightLightTemperature:
                        ConfigClient.nightLightTemperature
                    nightLightDayTemperature:
                        ConfigClient.nightLightDayTemperature
                    nightLightGradual: ConfigClient.nightLightGradual
                    hyprsunsetAvailable: ConfigClient.hyprsunsetAvailable
                    nightLightCurrentTemperature:
                        ConfigClient.nightLightCurrentTemperature
                    nightLightNextTransition:
                        ConfigClient.nightLightNextTransition
                    nightLightSunrise: ConfigClient.nightLightSunrise
                    nightLightSunset: ConfigClient.nightLightSunset
                    nightLightStatus: ConfigClient.nightLightStatus
                    serviceAvailable: CompositorClient.available
                    writable: CompositorClient.writable
                    catalogAvailable: CompositorClient.catalogAvailable
                    appearanceAvailable: CompositorClient.appearanceAvailable
                    appearanceProjectionAvailable: CompositorClient.appearanceProjectionAvailable
                    appearanceAnimationProjectionAvailable: CompositorClient.appearanceAnimationProjectionAvailable
                    busy: CompositorClient.busy
                    busyOperation: CompositorClient.busyOperation
                    appearanceOptions: CompositorClient.appearanceOptions
                    appearanceValues: root.appearanceValuesWithSharedVisual(CompositorClient.appearanceValues)
                    appearanceCurves: CompositorClient.appearanceCurves
                    appearanceAnimations: CompositorClient.appearanceAnimations
                    sharedBorderAvailable: ConfigClient.available
                    sharedBorderBusy: ConfigClient.busy
                    windowBorderSynced: ConfigClient.syncHyprlandWindowBorders
                    sharedBorderSyncState: CompositorClient.sharedBorderSyncState
                    sharedBorderSyncError: CompositorClient.sharedBorderSyncError
                    sharedBorderClientError: ConfigClient.lastErrorMessage
                    sharedBorderConfigRevisionToken: ConfigClient.revisionToken
                    sharedBorderVerifiedRevisionToken: CompositorClient.sharedBorderSourceRevisionToken

                    onShellAppearanceModeRequested: mode =>
                        root.requestShellAppearanceMode(mode)
                    onRetryLocationRequested: ConfigClient.retryLocation()
                    onShellAppearanceAutomationRequested: (
                        source,
                        scheduleMode,
                        darkStartMinute,
                        lightStartMinute,
                        locationSource,
                        hasLocation,
                        latitude,
                        longitude
                    ) => ConfigClient.setAppearanceAutomation(
                        source,
                        scheduleMode,
                        darkStartMinute,
                        lightStartMinute,
                        locationSource,
                        hasLocation,
                        latitude,
                        longitude
                    )
                    onNightLightSettingsRequested: (
                        nightLightEnabled,
                        automatic,
                        scheduleMode,
                        darkStartMinute,
                        lightStartMinute,
                        locationSource,
                        hasLocation,
                        latitude,
                        longitude,
                        nightTemperature,
                        dayTemperature,
                        gradual
                    ) => ConfigClient.setNightLightSettings(
                        nightLightEnabled,
                        automatic,
                        scheduleMode,
                        darkStartMinute,
                        lightStartMinute,
                        locationSource,
                        hasLocation,
                        latitude,
                        longitude,
                        nightTemperature,
                        dayTemperature,
                        gradual
                    )
                    sharedSpacingAvailable: ConfigClient.available
                    sharedSpacingBusy: ConfigClient.busy
                    windowSpacingSynced: ConfigClient.syncHyprlandWindowSpacing
                    sharedSpacingSyncState: CompositorClient.sharedSpacingSyncState
                    sharedSpacingSyncError: CompositorClient.sharedSpacingSyncError
                    sharedSpacingClientError: ConfigClient.lastErrorMessage
                    sharedSpacingConfigRevisionToken: ConfigClient.revisionToken
                    sharedSpacingVerifiedRevisionToken: CompositorClient.sharedSpacingSourceRevisionToken
                    revisionToken: CompositorClient.revisionToken
                    appliedRevision: CompositorClient.appliedRevision
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    appearanceErrorName: CompositorClient.appearanceErrorName
                    appearanceErrorMessage: CompositorClient.appearanceErrorMessage
                    errorName: root.appearanceCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    errorMessage: root.appearanceCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    retryApplyAvailable: CompositorClient.retryApplyAvailable
                    recoveryAvailable: CompositorClient.recoveryAvailable
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onOpenDisplaysRequested: root.currentPage = "displays"
                    onSaveRequested: (values, curves, animations) => CompositorClient.saveAppearance(values, curves, animations)
                    onRetryApplyRequested: CompositorClient.retryApply()
                    onRecoveryRequested: CompositorClient.recoverConfiguration()
                    onWindowBorderSyncRequested: sync => ConfigClient.setSharedBorder(ConfigClient.shellBorderEnabled, ConfigClient.shellBorderWidth, ConfigClient.shellBorderRadius, sync)
                    onRetrySharedBorderSyncRequested: CompositorClient.retrySharedBorderSync()
                    onWindowSpacingSyncRequested: sync => ConfigClient.setSharedSpacing(ConfigClient.shellInnerSpacing, ConfigClient.shellOuterSpacing, sync)
                    onRetrySharedSpacingSyncRequested: CompositorClient.retrySharedSpacingSync()
                }

                InputPage {
                    id: inputPage

                    objectName: "inputPage"
                    serviceAvailable: CompositorClient.available
                    writable: CompositorClient.writable
                    catalogAvailable: CompositorClient.catalogAvailable
                    inputAvailable: CompositorClient.inputAvailable
                    inputProjectionAvailable: CompositorClient.inputProjectionAvailable
                    busy: CompositorClient.busy
                    busyOperation: CompositorClient.busyOperation
                    // The page validates arrays recursively, including nested
                    // choices and vectors exposed by Qt as QVariantList.
                    inputOptions: inputPage.clone(CompositorClient.inputOptions)
                    inputValues: inputPage.clone(CompositorClient.inputValues)
                    inputGesturesProjectionAvailable: CompositorClient.inputGesturesProjectionAvailable
                    inputGestures: inputPage.clone(CompositorClient.inputGestures)
                    inputGestureCompatibility: inputPage.clone(CompositorClient.inputGestureCompatibility)
                    inputGestureActions: inputPage.clone(CompositorClient.inputGestureActions)
                    revisionToken: CompositorClient.revisionToken
                    appliedRevision: CompositorClient.appliedRevision
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    inputErrorName: CompositorClient.inputErrorName
                    inputErrorMessage: CompositorClient.inputErrorMessage
                    inputDeviceDiscoveryAvailable: CompositorClient.inputDeviceDiscoveryAvailable
                    inputDeviceDiscoveryBusy: CompositorClient.inputDeviceDiscoveryBusy
                    connectedInputDevices: CompositorClient.connectedInputDevices
                    inputDevicesObservedAtMs: CompositorClient.inputDevicesObservedAtMs
                    inputDeviceInventoryDigest: CompositorClient.inputDeviceInventoryDigest
                    inputDeviceUnaddressableCounts: CompositorClient.inputDeviceUnaddressableCounts
                    inputDeviceDiscoveryErrorName: CompositorClient.inputDeviceDiscoveryErrorName
                    inputDeviceDiscoveryErrorMessage: CompositorClient.inputDeviceDiscoveryErrorMessage
                    inputDeviceProjectionAvailable: CompositorClient.inputDeviceProjectionAvailable
                    savedInputDevices: CompositorClient.savedInputDevices
                    otherSavedInputDevices: CompositorClient.otherSavedInputDevices
                    inputDeviceProjectionRevisionToken: CompositorClient.inputDeviceProjectionRevisionToken
                    inputDeviceProjectionInventoryDigest: CompositorClient.inputDeviceProjectionInventoryDigest
                    inputDeviceProjectionErrorName: CompositorClient.inputDeviceProjectionErrorName
                    inputDeviceProjectionErrorMessage: CompositorClient.inputDeviceProjectionErrorMessage
                    sharedErrorName: root.inputCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    sharedErrorMessage: root.inputCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    retryApplyAvailable: CompositorClient.retryApplyAvailable
                    recoveryAvailable: CompositorClient.recoveryAvailable
                    sharedMutationBusy: root.sharedCompositorMutationBusy
                    sharedApplySafe: root.sharedCompositorApplySafe
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onRefreshConnectedInputDevicesRequested: CompositorClient.refreshConnectedInputDevices()
                    onKeyboardLayoutsRequested: keyboardLayouts.open()
                    onManageInputDeviceProfilesRequested: root.openHyprlandSection("devices")
                    onOpenDisplaysRequested: root.currentPage = "displays"
                    onSaveRequested: (values, gestures) => CompositorClient.saveInput(values, gestures)
                    onRetryApplyRequested: CompositorClient.retryApply()
                    onRecoveryRequested: CompositorClient.recoverConfiguration()
                }

                DisplaysPage {
                    id: displaysPage

                    objectName: "displaysPage"
                    serviceAvailable: CompositorClient.available && CompositorClient.displayDiscoveryAvailable
                    writable: CompositorClient.writable
                    busy: CompositorClient.busy
                    sharedMutationBusy: root.sharedCompositorMutationBusy
                    sharedApplySafe: root.sharedCompositorApplySafe
                    snapshot: CompositorClient.snapshot
                    connectedDisplays: CompositorClient.connectedDisplays
                    topologyDigest: CompositorClient.topologyDigest
                    observedAtMs: CompositorClient.displaysObservedAtMs
                    revision: CompositorClient.revision
                    appliedRevision: CompositorClient.appliedRevision
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    confirmationRevision: CompositorClient.displayConfirmationRevision
                    confirmationDeadlineMs: CompositorClient.displayConfirmationDeadlineMs
                    confirmationGeneration: CompositorClient.displayConfirmationGeneration
                    confirmationOwned: CompositorClient.displayConfirmationOwned
                    errorName: root.displaysCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    errorMessage: root.displaysCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onAdoptionRequested: CompositorClient.adoptManagedConfiguration()
                    onApplyRequested: CompositorClient.applyConfiguration()
                    onPreviewRequested: (outputs, timeoutSeconds) => CompositorClient.previewDisplayConfiguration(outputs, timeoutSeconds)
                    onConfirmRequested: CompositorClient.confirmDisplayConfiguration()
                    onRevertRequested: CompositorClient.revertDisplayConfiguration()
                }

                WindowsLayoutPage {
                    id: windowsLayoutPage

                    objectName: "windowsLayoutPage"
                    serviceAvailable: CompositorClient.available
                    writable: CompositorClient.writable
                    catalogAvailable: CompositorClient.catalogAvailable
                    windowsAvailable: CompositorClient.windowsAvailable
                    windowsProjectionAvailable: CompositorClient.windowsProjectionAvailable
                    busy: CompositorClient.busy
                    busyOperation: CompositorClient.busyOperation
                    windowsOptions: CompositorClient.windowsOptions
                    windowsValues: CompositorClient.windowsValues
                    revisionToken: CompositorClient.revisionToken
                    appliedRevision: CompositorClient.appliedRevision
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    windowsErrorName: CompositorClient.windowsErrorName
                    windowsErrorMessage: CompositorClient.windowsErrorMessage
                    sharedErrorName: root.windowsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    sharedErrorMessage: root.windowsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    retryApplyAvailable: CompositorClient.retryApplyAvailable
                    recoveryAvailable: CompositorClient.recoveryAvailable
                    sharedMutationBusy: root.sharedCompositorMutationBusy
                    sharedApplySafe: root.sharedCompositorApplySafe
                    previewAnimationsEnabled: !appearancePage.projectionInitialized || appearancePage.draftValue(appearancePage.animationsId) === true
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onOpenDisplaysRequested: root.currentPage = "displays"
                    onSaveRequested: values => CompositorClient.saveWindows(values)
                    onRetryApplyRequested: CompositorClient.retryApply()
                    onRecoveryRequested: CompositorClient.recoverConfiguration()
                }

                WorkspacesPage {
                    id: workspacesPage

                    objectName: "workspacesPage"
                    serviceAvailable: CompositorClient.available
                    writable: CompositorClient.writable
                    catalogAvailable: CompositorClient.catalogAvailable
                    workspacesAvailable: CompositorClient.workspacesAvailable
                    workspacesProjectionAvailable: CompositorClient.workspacesProjectionAvailable
                    workspaceRulesProjectionAvailable: CompositorClient.workspaceRulesProjectionAvailable
                    busy: CompositorClient.busy
                    busyOperation: CompositorClient.busyOperation
                    workspacesOptions: CompositorClient.workspacesOptions
                    workspacesValues: CompositorClient.workspacesValues
                    workspaceRules: CompositorClient.workspaceRules
                    revisionToken: CompositorClient.revisionToken
                    appliedRevision: CompositorClient.appliedRevision
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    workspacesErrorName: CompositorClient.workspacesErrorName
                    workspacesErrorMessage: CompositorClient.workspacesErrorMessage
                    sharedErrorName: root.workspacesCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    sharedErrorMessage: root.workspacesCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    retryApplyAvailable: CompositorClient.retryApplyAvailable
                    recoveryAvailable: CompositorClient.recoveryAvailable
                    sharedMutationBusy: root.sharedCompositorMutationBusy
                    sharedApplySafe: root.sharedCompositorApplySafe
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onOpenDisplaysRequested: root.currentPage = "displays"
                    onSaveRequested: (values, workspaceRules) => CompositorClient.saveWorkspaces(values, workspaceRules)
                    onRetryApplyRequested: CompositorClient.retryApply()
                    onRecoveryRequested: CompositorClient.recoverConfiguration()
                }

                KeyboardShortcutsPage {
                    id: keyboardShortcutsPage

                    objectName: "keyboardShortcutsPage"
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                }

                RulesPage {
                    id: rulesPage

                    objectName: "rulesPage"
                    serviceAvailable: CompositorClient.available
                    writable: CompositorClient.writable
                    catalogAvailable: CompositorClient.catalogAvailable
                    rulesAvailable: CompositorClient.rulesAvailable
                    rulesProjectionAvailable: CompositorClient.rulesProjectionAvailable
                    busy: CompositorClient.busy
                    busyOperation: CompositorClient.busyOperation
                    windowRules: CompositorClient.windowRules
                    layerRules: CompositorClient.layerRules
                    revisionToken: CompositorClient.revisionToken
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    rulesErrorName: CompositorClient.rulesErrorName
                    rulesErrorMessage: CompositorClient.rulesErrorMessage
                    sharedErrorName: root.rulesCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    sharedErrorMessage: root.rulesCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    retryApplyAvailable: CompositorClient.retryApplyAvailable
                    recoveryAvailable: CompositorClient.recoveryAvailable
                    sharedMutationBusy: root.sharedCompositorMutationBusy
                    sharedApplySafe: root.sharedCompositorApplySafe
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onOpenDisplaysRequested: root.currentPage = "displays"
                    onSaveRequested: (windowRules, layerRules) => CompositorClient.saveRules(windowRules, layerRules)
                    onRetryApplyRequested: CompositorClient.retryApply()
                    onRecoveryRequested: CompositorClient.recoverConfiguration()
                }

                AdvancedPage {
                    id: advancedPage

                    objectName: "advancedPage"
                    serviceAvailable: CompositorClient.available
                    writable: CompositorClient.writable
                    catalogAvailable: CompositorClient.catalogAvailable
                    advancedAvailable: CompositorClient.advancedAvailable
                    advancedProjectionAvailable: CompositorClient.advancedProjectionAvailable
                    busy: CompositorClient.busy
                    busyOperation: CompositorClient.busyOperation
                    advancedOptions: CompositorClient.advancedOptions
                    advancedValues: CompositorClient.advancedValues
                    revisionToken: CompositorClient.revisionToken
                    appliedRevision: CompositorClient.appliedRevision
                    loadState: CompositorClient.loadState
                    managementState: CompositorClient.managementState
                    applyState: CompositorClient.applyState
                    requiredActivation: CompositorClient.requiredActivation
                    sessionConfigurationState: CompositorClient.sessionConfigurationState
                    desiredStaged: CompositorClient.desiredStaged
                    confirmationState: CompositorClient.displayConfirmationState
                    advancedErrorName: CompositorClient.advancedErrorName
                    advancedErrorMessage: CompositorClient.advancedErrorMessage
                    sharedErrorName: root.advancedCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                    sharedErrorMessage: root.advancedCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                    retryApplyAvailable: CompositorClient.retryApplyAvailable
                    recoveryAvailable: CompositorClient.recoveryAvailable
                    sharedMutationBusy: root.sharedCompositorMutationBusy
                    sharedApplySafe: root.sharedCompositorApplySafe
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onRefreshRequested: CompositorClient.refresh()
                    onOpenDisplaysRequested: root.currentPage = "displays"
                    onSaveRequested: values => CompositorClient.saveAdvanced(values)
                    onRetryApplyRequested: CompositorClient.retryApply()
                    onRecoveryRequested: CompositorClient.recoverConfiguration()
                }

                ComponentsPage {
                    id: componentsPage
                    objectName: "componentsPage"
                    managerAvailable: ComponentManagerClient.available
                    managerBusy: ComponentManagerClient.busy
                    managerCatalogDigest: ComponentManagerClient.catalogDigest
                    components: ComponentManagerClient.components
                    managerError: ComponentManagerClient.lastError
                    inspectionBusy: ComponentManagerClient.inspectionBusy
                    packageOperationBusy: ComponentManagerClient.packageOperationBusy
                    inspectionReview: ComponentManagerClient.inspectionReview
                    inspectionToken: ComponentManagerClient.inspectionToken
                    packageError: ComponentManagerClient.packageError
                    pluginFolderPath: ComponentManagerClient.pluginFolderPath
                    pluginFolders: ComponentManagerClient.pluginFolders
                    pluginFoldersScanned: ComponentManagerClient.pluginFoldersScanned
                    folderOperationBusy: ComponentManagerClient.folderOperationBusy
                    showingHiddenFolders: ComponentManagerClient.showingHiddenFolders
                    hiddenFolderCount: ComponentManagerClient.hiddenFolderCount
                    configAvailable: ComponentConfigClient.available
                    configCatalogAvailable: ComponentConfigClient.catalogAvailable
                    configWritable: ["normal", "recovered", "defaulted"].includes(ComponentConfigClient.loadState)
                    configBusy: ComponentConfigClient.busy
                    configCatalogDigest: ComponentConfigClient.catalogDigest
                    configSnapshot: ComponentConfigClient.snapshot
                    pendingComponentId: ComponentConfigClient.pendingComponentId
                    lastErrorComponentId: ComponentConfigClient.lastErrorComponentId
                    configError: ComponentConfigClient.lastErrorMessage
                    runtimeAvailable: ComponentRuntimeClient.available && ComponentRuntimeClient.runtimeHealthAvailable
                    thirdPartySafeMode: ComponentRuntimeClient.thirdPartySafeMode
                    runtimeStates: ComponentRuntimeClient.runtimeStates
                    runtimeRetryBusyComponentId: ComponentRuntimeClient.runtimeRetryBusyComponentId
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                    onComponentEnabledRequested: (componentId, packageDigest, enabled) => ComponentConfigClient.setComponentEnabled(componentId, packageDigest, enabled)
                    onRefreshPluginFoldersRequested: includeHidden => ComponentManagerClient.refreshPluginFolders(includeHidden)
                    onInspectPluginFolderRequested: (folder, digest) => ComponentManagerClient.inspectPluginFolder(folder, digest)
                    onDismissPluginFolderRequested: (folder, digest) => ComponentManagerClient.dismissPluginFolder(folder, digest)
                    onInspectPackageRequested: packageUrl => ComponentManagerClient.inspectPackage(packageUrl)
                    onCancelInspectionRequested: ComponentManagerClient.cancelInspection()
                    onInstallInspectedPackageRequested: ComponentManagerClient.installInspectedPackage()
                    onPackageRemovalRequested: (componentId, packageDigest, catalogDigest) => ComponentManagerClient.removeComponent(componentId, packageDigest, catalogDigest)
                    onComponentSettingsRequested: (componentId, packageDigest, settings) => ComponentConfigClient.setComponentSettings(componentId, packageDigest, settings)
                    onComponentAdoptionRequested: (componentId, packageDigest, defaultComponentSettings) => ComponentConfigClient.adoptComponentPackage(componentId, packageDigest, defaultComponentSettings)
                    onComponentAddToBarRequested: (componentId, packageDigest, defaultComponentSettings) => ComponentConfigClient.addComponentToBar(componentId, packageDigest, defaultComponentSettings)
                    onComponentRetryRequested: (componentId, packageDigest) => ComponentRuntimeClient.retryComponent(componentId, packageDigest)
                }

                StackLayout {
                    id: hyprlandPages

                    objectName: "hyprlandPages"
                    currentIndex: root.hyprlandSection === "catalog" ? 1 : root.hyprlandSection === "bindings" ? 2 : root.hyprlandSection === "devices" ? 3 : root.hyprlandSection === "environment" ? 4 : root.hyprlandSection === "permissions" ? 5 : 0

                    HyprlandOverviewPage {
                        id: hyprlandOverviewPage

                        objectName: "hyprlandOverviewPage"
                        allOptions: CompositorClient.allOptions

                        onOpenCategoryRequested: categoryId => {
                            root.hyprlandCategory = categoryId;
                            root.hyprlandSection = "catalog";
                        }
                        onOpenSurfaceRequested: pageId => root.openHyprlandSurface(pageId)
                    }

                    HyprlandCatalogPage {
                        id: hyprlandCatalogPage

                        objectName: "hyprlandCatalogPage"
                        onKeyboardLayoutsRequested: keyboardLayouts.open()
                        categoryId: root.hyprlandCategory
                        serviceAvailable: CompositorClient.available
                        writable: CompositorClient.writable
                        allOptionsAvailable: CompositorClient.allOptionsAvailable
                        busy: CompositorClient.busy
                        busyOperation: CompositorClient.busyOperation
                        revisionToken: CompositorClient.revisionToken
                        managementState: CompositorClient.managementState
                        applyState: CompositorClient.applyState
                        requiredActivation: CompositorClient.requiredActivation
                        sessionConfigurationState: CompositorClient.sessionConfigurationState
                        desiredStaged: CompositorClient.desiredStaged
                        errorName: CompositorClient.allOptionsErrorName
                        errorMessage: CompositorClient.allOptionsErrorMessage.length > 0 ? CompositorClient.allOptionsErrorMessage : root.hyprlandOptionsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                        allOptions: CompositorClient.allOptions
                        allValues: CompositorClient.allValues
                        contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                        onBackRequested: root.hyprlandSection = "overview"
                        onRefreshRequested: CompositorClient.refresh()
                        onSaveRequested: values => CompositorClient.saveOptions(values)
                        retryApplyAvailable: CompositorClient.retryApplyAvailable
                        onRetryApplyRequested: CompositorClient.retryApply()
                        onOpenSurfaceRequested: pageId => root.openHyprlandSurface(pageId)
                    }

                    BindingsPage {
                        id: bindingsPage

                        objectName: "bindingsPage"
                        serviceAvailable: CompositorClient.available
                        writable: CompositorClient.writable
                        catalogAvailable: CompositorClient.catalogAvailable
                        bindingsAvailable: CompositorClient.bindingsAvailable
                        bindingsProjectionAvailable: CompositorClient.bindingsProjectionAvailable
                        actionCatalogAvailable: CompositorClient.actionCatalogAvailable
                        busy: CompositorClient.busy
                        busyOperation: CompositorClient.busyOperation
                        revisionToken: CompositorClient.revisionToken
                        managementState: CompositorClient.managementState
                        applyState: CompositorClient.applyState
                        requiredActivation: CompositorClient.requiredActivation
                        sessionConfigurationState: CompositorClient.sessionConfigurationState
                        desiredStaged: CompositorClient.desiredStaged
                        confirmationState: CompositorClient.displayConfirmationState
                        bindings: CompositorClient.bindings
                        defaultBindings: CompositorClient.defaultBindings
                        brightnessKeyBindings: CompositorClient.brightnessKeyBindings
                        mediaKeyBindings: CompositorClient.mediaKeyBindings
                        submaps: CompositorClient.submaps
                        bindingActions: CompositorClient.bindingActions
                        bindingsErrorName: CompositorClient.bindingsErrorName
                        bindingsErrorMessage: CompositorClient.bindingsErrorMessage
                        sharedErrorName: root.bindingsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                        sharedErrorMessage: root.bindingsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                        retryApplyAvailable: CompositorClient.retryApplyAvailable
                        recoveryAvailable: CompositorClient.recoveryAvailable
                        sharedMutationBusy: root.sharedCompositorMutationBusy
                        sharedApplySafe: root.sharedCompositorApplySafe
                        contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                        onBackRequested: root.hyprlandSection = "overview"
                        onRefreshRequested: CompositorClient.refresh()
                        onOpenDisplaysRequested: root.currentPage = "displays"
                        onSaveRequested: (bindings, submaps) => CompositorClient.saveBindings(bindings, submaps)
                        onRetryApplyRequested: CompositorClient.retryApply()
                        onRecoveryRequested: CompositorClient.recoverConfiguration()
                    }

                    InputDevicesPage {
                        id: inputDevicesPage

                        objectName: "inputDevicesPage"
                        serviceAvailable: CompositorClient.available
                        writable: CompositorClient.writable
                        catalogAvailable: CompositorClient.catalogAvailable
                        inputDevicesAvailable: CompositorClient.inputDevicesAvailable
                        inputDevicesProjectionAvailable: CompositorClient.inputDevicesProjectionAvailable
                        busy: CompositorClient.busy
                        busyOperation: CompositorClient.busyOperation
                        inputDevices: inputDevicesPage.clone(CompositorClient.inputDevices)
                        inputDeviceDiscoveryAvailable: CompositorClient.inputDeviceDiscoveryAvailable
                        inputDeviceDiscoveryBusy: CompositorClient.inputDeviceDiscoveryBusy
                        connectedInputDevices: inputDevicesPage.clone(CompositorClient.connectedInputDevices)
                        inputDevicesObservedAtMs: CompositorClient.inputDevicesObservedAtMs
                        inputDeviceInventoryDigest: CompositorClient.inputDeviceInventoryDigest
                        inputDeviceProjectionAvailable: CompositorClient.inputDeviceProjectionAvailable
                        savedInputDevices: inputDevicesPage.clone(CompositorClient.savedInputDevices)
                        inputDeviceProjectionRevisionToken: CompositorClient.inputDeviceProjectionRevisionToken
                        inputDeviceProjectionInventoryDigest: CompositorClient.inputDeviceProjectionInventoryDigest
                        allValues: CompositorClient.allOptionsAvailable ? CompositorClient.allValues : ({})
                        revisionToken: CompositorClient.revisionToken
                        loadState: CompositorClient.loadState
                        managementState: CompositorClient.managementState
                        applyState: CompositorClient.applyState
                        requiredActivation: CompositorClient.requiredActivation
                        sessionConfigurationState: CompositorClient.sessionConfigurationState
                        desiredStaged: CompositorClient.desiredStaged
                        confirmationState: CompositorClient.displayConfirmationState
                        inputDevicesErrorName: CompositorClient.inputDevicesErrorName
                        inputDevicesErrorMessage: CompositorClient.inputDevicesErrorMessage
                        sharedErrorName: root.inputDevicesCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                        sharedErrorMessage: root.inputDevicesCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                        retryApplyAvailable: CompositorClient.retryApplyAvailable
                        recoveryAvailable: CompositorClient.recoveryAvailable
                        sharedMutationBusy: root.sharedCompositorMutationBusy
                        sharedApplySafe: root.sharedCompositorApplySafe
                        contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                        onBackRequested: root.hyprlandSection = "overview"
                        onRefreshRequested: CompositorClient.refresh()
                        onOpenDisplaysRequested: root.currentPage = "displays"
                        onSaveRequested: inputDevices => CompositorClient.saveInputDevices(inputDevices)
                        onRefreshConnectedInputDevicesRequested: CompositorClient.refreshConnectedInputDevices()
                        onRetryApplyRequested: CompositorClient.retryApply()
                        onRecoveryRequested: CompositorClient.recoverConfiguration()
                    }

                    EnvironmentVariablesPage {
                        id: environmentVariablesPage

                        objectName: "environmentVariablesPage"
                        serviceAvailable: CompositorClient.available
                        writable: CompositorClient.writable
                        catalogAvailable: CompositorClient.catalogAvailable
                        environmentAvailable: CompositorClient.environmentAvailable
                        environmentProjectionAvailable: CompositorClient.environmentProjectionAvailable
                        uwsmIntegrationAvailable: false
                        busy: CompositorClient.busy
                        busyOperation: CompositorClient.busyOperation
                        environmentVariables: CompositorClient.environmentVariables
                        revisionToken: CompositorClient.revisionToken
                        loadState: CompositorClient.loadState
                        managementState: CompositorClient.managementState
                        applyState: CompositorClient.applyState
                        requiredActivation: CompositorClient.requiredActivation
                        sessionConfigurationState: CompositorClient.sessionConfigurationState
                        desiredStaged: CompositorClient.desiredStaged
                        confirmationState: CompositorClient.displayConfirmationState
                        environmentErrorName: CompositorClient.environmentErrorName
                        environmentErrorMessage: CompositorClient.environmentErrorMessage
                        sharedErrorName: root.environmentCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                        sharedErrorMessage: root.environmentCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                        retryApplyAvailable: CompositorClient.retryApplyAvailable
                        recoveryAvailable: CompositorClient.recoveryAvailable
                        sharedMutationBusy: root.sharedCompositorMutationBusy
                        sharedApplySafe: root.sharedCompositorApplySafe
                        contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                        onBackRequested: root.hyprlandSection = "overview"
                        onRefreshRequested: CompositorClient.refresh()
                        onOpenDisplaysRequested: root.currentPage = "displays"
                        onSaveRequested: environmentVariables => CompositorClient.saveEnvironment(environmentVariables)
                        onRetryApplyRequested: CompositorClient.retryApply()
                        onRecoveryRequested: CompositorClient.recoverConfiguration()
                    }

                    PermissionsPage {
                        id: permissionsPage

                        objectName: "permissionsPage"
                        serviceAvailable: CompositorClient.available
                        writable: CompositorClient.writable
                        catalogAvailable: CompositorClient.catalogAvailable
                        permissionsAvailable: CompositorClient.permissionsAvailable
                        permissionsProjectionAvailable: CompositorClient.permissionsProjectionAvailable
                        busy: CompositorClient.busy
                        busyOperation: CompositorClient.busyOperation
                        permissions: CompositorClient.permissions
                        revisionToken: CompositorClient.revisionToken
                        loadState: CompositorClient.loadState
                        managementState: CompositorClient.managementState
                        applyState: CompositorClient.applyState
                        requiredActivation: CompositorClient.requiredActivation
                        sessionConfigurationState: CompositorClient.sessionConfigurationState
                        desiredStaged: CompositorClient.desiredStaged
                        confirmationState: CompositorClient.displayConfirmationState
                        permissionErrorName: CompositorClient.permissionErrorName
                        permissionErrorMessage: CompositorClient.permissionErrorMessage
                        sharedErrorName: root.permissionsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorName : ""
                        sharedErrorMessage: root.permissionsCompositorError(CompositorClient.lastErrorOperation) ? CompositorClient.lastErrorMessage : ""
                        retryApplyAvailable: CompositorClient.retryApplyAvailable
                        recoveryAvailable: CompositorClient.recoveryAvailable
                        sharedMutationBusy: root.sharedCompositorMutationBusy
                        sharedApplySafe: root.sharedCompositorApplySafe
                        contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28

                        onBackRequested: root.hyprlandSection = "overview"
                        onRefreshRequested: CompositorClient.refresh()
                        onOpenDisplaysRequested: root.currentPage = "displays"
                        onSaveRequested: permissions => CompositorClient.savePermissions(permissions)
                        onRetryApplyRequested: CompositorClient.retryApply()
                        onRecoveryRequested: CompositorClient.recoverConfiguration()
                    }
                }

                WallpaperPage {
                    id: wallpaperPage
                    configuration: ConfigClient
                    runtime: WallpaperClient
                    library: WallpaperLibrary {}
                    active: root.currentPage === "wallpaper"
                    animationsEnabled: !appearancePage.projectionInitialized || appearancePage.draftValue(appearancePage.animationsId) === true
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                }

                ColorsPage {
                    id: colorsPage
                    configuration: ConfigClient
                    runtime: ColorClient
                    screenPicker: ScreenColorPicker {}
                    active: root.currentPage === "colors"
                    onBackRequested: root.currentPage = "appearance"
                }

                TimePage {
                    hourCycle: ConfigClient.timeHourCycle
                    localeName: ConfigClient.timeLocale
                    leadingZero: ConfigClient.timeLeadingZero
                    showPeriod: ConfigClient.timeShowPeriod
                    showSeconds: ConfigClient.timeShowSeconds
                    secondsSupported: ConfigClient.timeShowSecondsSupported
                    serviceAvailable: ConfigClient.available
                    preferencesSupported: ConfigClient.timePreferencesSupported
                    busy: ConfigClient.busy
                    errorText: ConfigClient.lastErrorOperation === "time-preferences" ? ConfigClient.lastErrorMessage : ""
                    recoveryState: ConfigClient.recoveryState
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                    onPreferencesRequested: (cycle, region, zero, period) => ConfigClient.setTimePreferences(cycle, region, zero, period)
                    onResetRequested: ConfigClient.resetTimePreferences()
                    onSecondsRequested: seconds => ConfigClient.setTimeShowSeconds(seconds)
                }

                LockLoginPage {
                    id: lockLoginPage
                    configuration: ConfigClient
                    runtime: LockClient
                    idleRuntime: IdleLockClient
                    loginRuntime: LoginClient
                    wallpaperRuntime: WallpaperClient
                    active: root.currentPage === "lock-login"
                    onPageRequested: page => root.currentPage = page
                }

                OnlineAccountsPage {
                    serviceAvailable: AccountsClient.available
                    emaildComponentAvailable: root.emaildComponentState.available
                    emaildComponentEnabled: root.emaildComponentState.enabled
                    googleAvailable: AccountsClient.googleAvailable
                    microsoftAvailable: AccountsClient.microsoftAvailable
                    fastmailAvailable: AccountsClient.fastmailAvailable
                    dropboxAvailable: AccountsClient.dropboxAvailable
                    protonMailAvailable: AccountsClient.protonMailAvailable
                    protonDriveAvailable: AccountsClient.protonDriveAvailable
                    icloudDriveAvailable: AccountsClient.icloudDriveAvailable
                    icloudDriveChallenge: AccountsClient.icloudDriveChallenge
                    icloudDriveChallengeHint: AccountsClient.icloudDriveChallengeHint
                    caldavAvailable: AccountsClient.caldavAvailable
                    calendarSharingAvailable: AccountsClient.calendarSharingAvailable
                    serviceModelVersion: AccountsClient.serviceModelVersion
                    storeReady: AccountsClient.storeReady
                    busy: AccountsClient.busy
                    accounts: AccountsClient.accounts
                    errorText: AccountsClient.errorMessage
                    notice: AccountsClient.notice
                    operation: AccountsClient.operation
                    cancelling: AccountsClient.cancelling
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                    onAddRequested: (server, accountId) => AccountsClient.beginNextcloud(server, accountId)
                    onGoogleAddRequested: accountId => AccountsClient.beginGoogle(accountId)
                    onMicrosoftAddRequested: accountId => AccountsClient.beginMicrosoft(accountId)
                    onFastmailAddRequested: accountId => AccountsClient.beginFastmail(accountId)
                    onDropboxAddRequested: accountId => AccountsClient.beginDropboxFiles(accountId)
                    onProtonMailConnectRequested: (accountId, mailboxIdentity, bridgePassword,
                        imapPort, imapSecurity, smtpPort, smtpSecurity, certificateSha256) =>
                        AccountsClient.beginProtonBridgeEmail(accountId, mailboxIdentity, bridgePassword,
                            imapPort, imapSecurity, smtpPort, smtpSecurity, certificateSha256)
                    onProtonDriveConnectRequested: accountId => AccountsClient.beginProtonDriveFiles(accountId)
                    onIcloudDriveConnectRequested: (accountId, appleAccount, primaryPassword,
                        retainPrimaryPassword) => AccountsClient.beginICloudDriveFiles(accountId,
                            appleAccount, primaryPassword, retainPrimaryPassword)
                    onIcloudDriveChallengeSubmitted: response => AccountsClient.submitICloudDriveChallenge(response)
                    onIcloudDrivePromptResetRequested: AccountsClient.clearICloudDrivePrompt()
                    onServiceAuthorizationRequested: (accountId, serviceKind) => AccountsClient.authorizeService(accountId, serviceKind)
                    onCaldavAddRequested: (provider, server, loginName, appPassword, accountId) => AccountsClient.beginCalDav(provider, server, loginName, appPassword, accountId)
                    onCalendarsConnectRequested: (accountId, loginName, appPassword) => AccountsClient.connectCalendars(accountId, loginName, appPassword)
                    onCalendarsCheckRequested: accountId => AccountsClient.checkCalendars(accountId)
                    onCalendarsDisconnectRequested: accountId => AccountsClient.disconnectCalendars(accountId)
                    onCalendarSharingRequested: (accountId, enabled) => AccountsClient.setCalendarSharing(accountId, enabled)
                    onMailConnectRequested: (accountId, provider, incomingHost, incomingPort, incomingSecurity,
                        incomingLogin, incomingPassword, outgoingHost, outgoingPort, outgoingSecurity,
                        outgoingLogin, outgoingPassword) => AccountsClient.beginMailPassword(accountId, provider,
                            incomingHost, incomingPort, incomingSecurity, incomingLogin, incomingPassword,
                            outgoingHost, outgoingPort, outgoingSecurity, outgoingLogin, outgoingPassword)
                    onEmailCheckRequested: accountId => AccountsClient.checkEmail(accountId)
                    onEmailDisconnectRequested: accountId => AccountsClient.disconnectEmail(accountId)
                    onEmailConsumerStateRequested: (accountId, activationState, backgroundEnabled) =>
                        AccountsClient.setEmailConsumerState(accountId, activationState,
                                                             backgroundEnabled)
                    onFilesConnectRequested: (accountId, provider, server, loginName, appPassword) =>
                        AccountsClient.connectFiles(accountId, provider, server, loginName, appPassword)
                    onFilesCheckRequested: accountId => AccountsClient.checkFiles(accountId)
                    onFilesDisconnectRequested: accountId => AccountsClient.disconnectFiles(accountId)
                    onCheckRequested: accountId => AccountsClient.checkAccount(accountId)
                    onRemoveRequested: accountId => AccountsClient.removeAccount(accountId)
                    onCancelRequested: AccountsClient.cancel()
                    onRefreshRequested: AccountsClient.refresh()
                }

                DesktopLayoutSettingsPage {
                    framePage: root.currentPage === "frame"
                    connectedFrameOutput: ConfigClient.connectedFrameOutput
                    standaloneBarOutput: ConfigClient.standaloneBarOutput
                    standaloneDockOutput: ConfigClient.standaloneDockOutput
                    standaloneDockEdge: ConfigClient.standaloneDockEdge
                    standaloneBarEdge: ConfigClient.standaloneBarEdge
                    connectedFrameBarEdge: ConfigClient.connectedFrameBarEdge
                    connectedFrameDockEdge: ConfigClient.connectedFrameDockEdge
                    dockVisibilityMode: ConfigClient.dockVisibilityMode
                    connectedFrameOutputSupported: ConfigClient.connectedFrameOutputSupported
                    connectedFrameOutputError: ConfigClient.lastErrorOperation === "connected-frame-output"
                        ? ConfigClient.lastErrorMessage : ""
                    onConnectedFrameOutputRequested: output => ConfigClient.setConnectedFrameOutput(output)
                    standaloneDockOutputSupported: ConfigClient.standaloneDockOutputSupported
                    standaloneDockOutputError: ConfigClient.lastErrorOperation === "standalone-dock-output"
                        ? ConfigClient.lastErrorMessage : ""
                    onStandaloneDockOutputRequested: output => ConfigClient.setStandaloneDockOutput(output)
                    standaloneDockEdgeSupported: ConfigClient.standaloneDockEdgeSupported
                    fourEdgesSupported: ConfigClient.standaloneBarEdgeSupported
                    connectedFrameBarEdgeSupported: ConfigClient.connectedFrameBarEdgeSupported
                    connectedFrameDockEdgeSupported: ConfigClient.connectedFrameDockEdgeSupported
                    dockVisibilityModeSupported: ConfigClient.dockVisibilityModeSupported
                    standaloneDockConflicts: root.placementConflicts("dock", false, ConfigClient.revisionToken)
                    frameBarConflicts: root.placementConflicts("bar", true, ConfigClient.revisionToken)
                    frameDockConflicts: root.placementConflicts("dock", true, ConfigClient.revisionToken)
                    connectedFrameBarEdgeError: ConfigClient.lastErrorOperation === "connected-frame-bar-edge" ? ConfigClient.lastErrorMessage : ""
                    connectedFrameDockEdgeError: ConfigClient.lastErrorOperation === "connected-frame-dock-edge" ? ConfigClient.lastErrorMessage : ""
                    dockVisibilityModeError: ConfigClient.lastErrorOperation === "dock-visibility-mode" ? ConfigClient.lastErrorMessage : ""
                    onConnectedFrameBarEdgeRequested: edge => ConfigClient.setConnectedFrameBarEdge(edge)
                    onConnectedFrameDockEdgeRequested: edge => ConfigClient.setConnectedFrameDockEdge(edge)
                    onDockVisibilityModeRequested: value => ConfigClient.setDockVisibilityMode(value)
                    standaloneDockEdgeError: ConfigClient.lastErrorOperation === "standalone-dock-edge"
                        ? ConfigClient.lastErrorMessage : ""
                    onStandaloneDockEdgeRequested: edge => ConfigClient.setStandaloneDockEdge(edge)
                    barInnerSpacing: ConfigClient.shellInnerSpacing
                    dockIconSizeSupported: ConfigClient.dockIconSizeSupported
                    minimumDockIconSize: ConfigClient.minimumDockIconSize
                    maximumDockIconSize: ConfigClient.maximumDockIconSize
                    defaultDockIconSize: ConfigClient.defaultDockIconSize
                    dockIconSizeError: ConfigClient.lastErrorOperation === "dock-icon-size"
                        ? ConfigClient.lastErrorMessage : ""
                    onDockIconSizeRequested: size => ConfigClient.setDockIconSize(size)
                    onDockIconSizeResetRequested: ConfigClient.resetDockIconSize()
                    dockItemSpacingSupported: ConfigClient.dockItemSpacingSupported
                    minimumDockItemSpacing: ConfigClient.minimumDockItemSpacing
                    maximumDockItemSpacing: ConfigClient.maximumDockItemSpacing
                    defaultDockItemSpacing: ConfigClient.defaultDockItemSpacing
                    dockItemSpacingError: ConfigClient.lastErrorOperation === "dock-item-spacing"
                        ? ConfigClient.lastErrorMessage : ""
                    onDockItemSpacingRequested: spacing => ConfigClient.setDockItemSpacing(spacing)
                    onDockItemSpacingResetRequested: ConfigClient.resetDockItemSpacing()
                    dockPinsSupported: ConfigClient.dockPinsSupported
                    dockPinReorderSupported: ConfigClient.dockPinReorderSupported
                    maximumDockPins: ConfigClient.maximumDockPins
                    installedApps: launcherPage.applicationCache
                    catalogComplete: launcherPage.fullCatalogObserved
                    catalogStatus: LauncherController.catalogStatus
                    pinError: ConfigClient.lastErrorOperation === "dock-pin" ? ConfigClient.lastErrorMessage : ""
                    onAddDockPinRequested: id => ConfigClient.addDockPin(id)
                    onRemoveDockPinRequested: id => ConfigClient.removeDockPin(id)
                    onMoveDockPinBeforeRequested: (id, before) => ConfigClient.moveDockPinBefore(id, before)
                    onReplaceDockPinRequested: (oldId, newId) => ConfigClient.replaceDockPin(oldId, newId)
                    minimumInnerRadius: ConfigClient.minimumFrameInnerRadius
                    maximumInnerRadius: ConfigClient.maximumFrameInnerRadius
                    defaultInnerRadius: ConfigClient.defaultFrameInnerRadius
                    innerRadiusSupported: ConfigClient.frameInnerRadiusSupported
                    innerRadiusError: ConfigClient.lastErrorOperation === "frame-inner-radius"
                        ? ConfigClient.lastErrorMessage : ""
                    onInnerRadiusRequested: radius => ConfigClient.setFrameInnerRadius(radius)
                    onInnerRadiusResetRequested: ConfigClient.resetFrameInnerRadius()
                    minimumRailThickness: ConfigClient.minimumFrameRailThickness
                    maximumRailThickness: ConfigClient.maximumFrameRailThickness
                    defaultRailThickness: ConfigClient.defaultFrameRailThickness
                    railThicknessSupported: ConfigClient.frameRailThicknessSupported
                    railThicknessError: ConfigClient.lastErrorOperation === "frame-rail-thickness"
                        ? ConfigClient.lastErrorMessage : ""
                    onRailThicknessRequested: thickness => ConfigClient.setFrameRailThickness(thickness)
                    onRailThicknessResetRequested: ConfigClient.resetFrameRailThickness()
                    dockEnabled: ConfigClient.dockEnabled
                    connectedFrameEnabled: ConfigClient.connectedFrameEnabled
                    railThickness: ConfigClient.frameRailThickness
                    innerRadius: ConfigClient.frameInnerRadius
                    dockVisible: root.previewDockVisible
                    dockPins: root.dockPins
                    dockIconSize: ConfigClient.dockIconSize
                    dockItemSpacing: ConfigClient.dockItemSpacing
                    serviceAvailable: ConfigClient.available
                    preferenceSupported: framePage ? ConfigClient.connectedFrameSupported : ConfigClient.dockSupported
                    busy: ConfigClient.busy
                    barAttached: ConfigClient.barAttachmentMode === "always-attached"
                    barHeight: ConfigClient.barHeight
                    outerSpacing: ConfigClient.shellOuterSpacing
                    borderWidth: ConfigClient.shellBorderEnabled ? ConfigClient.shellBorderWidth : 0
                    cornerRadius: ConfigClient.shellBorderRadius
                    errorText: ConfigClient.lastErrorOperation === (framePage ? "connected-frame-enabled" : "dock-enabled")
                        ? ConfigClient.lastErrorMessage : ""
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                    onPreferenceRequested: enabled => {
                        if (framePage)
                            ConfigClient.setConnectedFrameEnabled(enabled);
                        else
                            ConfigClient.setDockEnabled(enabled);
                    }
                    onResetRequested: {
                        if (framePage)
                            ConfigClient.resetConnectedFrameEnabled();
                        else
                            ConfigClient.resetDockEnabled();
                    }
                }

                NotificationsPage {
                    contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                    historyEnabled: ConfigClient.notificationHistoryEnabled
                    serviceAvailable: ConfigClient.available
                    historySupported: ConfigClient.notificationHistorySupported
                    busy: ConfigClient.busy
                    errorText: ConfigClient.lastErrorOperation === "notification-history-enabled"
                        ? ConfigClient.lastErrorMessage : ""
                    onHistoryRequested: enabled => ConfigClient.setNotificationHistoryEnabled(enabled)
                }

                Loader {
                    active: root.visible && root.currentPage === "audio"
                    sourceComponent: AudioSettingsPage {
                        contentTopMargin: shellHealthWarning.warningVisible ? 0 : 28
                        settings: AudioSettingsClient { active: true }
                        outputClient: AudioClient
                        inputClient: MicrophoneClient
                    }
                }

                Loader {
                    active: root.visible && root.currentPage === "network"
                    sourceComponent: Loader {
                        id: networkPages
                        sourceComponent: ({
                            ip: ipPage, traffic: trafficPage, firewall: firewallPage,
                            vpn: sharingPage, hotspot: sharingPage
                        })[root.networkSection] ?? connectionsPage
                        Component {
                            id: connectionsPage
                            NetworkPanel {
                                objectName: "networkSettingsPage"
                                settingsPage: true
                                network: NetworkClient { active: true }
                                wifi: WifiClient { active: true }
                                onFirewallRequested: root.networkSection = "firewall"
                                onTrafficRequested: root.networkSection = "traffic"
                                onSharingRequested: section => root.networkSection = section
                                onIpRequested: root.networkSection = "ip"
                            }
                        }
                        Component {
                            id: trafficPage
                            NetworkPerformancePage { onBackRequested: root.networkSection = "" }
                        }
                        Component {
                            id: sharingPage
                            NetworkSharingPage {
                                section: root.networkSection
                                onBackRequested: root.networkSection = ""
                            }
                        }
                        Component {
                            id: ipPage
                            NetworkIpPage {
                                ipClient: NetworkIpClient {}
                                wifi: WifiClient { active: true }
                                onNetworkRequested: root.networkSection = ""
                            }
                        }
                        Component {
                            id: firewallPage
                            FirewallPage {
                                firewall: FirewallClient { active: true }
                                onNetworkRequested: root.networkSection = ""
                            }
                        }
                    }
                }

                Loader {
                    active: root.visible && root.currentPage === "power"
                    sourceComponent: PowerSettingsPage {
                        PowerActions { id: powerCapabilities; active: true }
                        powerProfiles: PowerProfiles { active: true }
                        backlight: Backlight { active: true }
                        chargeLimits: ChargeLimits { active: true }
                        warningPreferences: ConfigClient
                        hibernateSupported: powerCapabilities.hibernateSupported
                        instanceId: root.powerInstanceId
                        order: barPage.widgetOrder
                        snapshot: barPage.widgetSnapshot
                        catalog: barPage.widgetCatalog
                        writable: barPage.componentWritable && barPage.componentCatalogAvailable
                            && barPage.componentServiceAvailable
                        busy: barPage.componentBusy
                        errorText: ComponentConfigClient.lastErrorComponentId === componentId
                            || !ComponentConfigClient.lastErrorComponentId ? ComponentConfigClient.lastErrorMessage : ""
                        onInstanceRequested: id => root.powerInstanceId = id
                        onSaveRequested: changes => ComponentConfigClient.replaceSnapshot(changes)
                        onEnableRequested: (digest, value) => ComponentConfigClient.setComponentEnabled(componentId, digest, value)
                        onAddRequested: digest => ComponentConfigClient.addComponentToBar(componentId, digest, {})
                    }
                }

                Loader {
                    active: root.visible && root.currentPage === "bluetooth"
                    sourceComponent: BluetoothSettingsPage {
                        bluetooth: BluetoothClient { active: SessionLockState.desktopVisible }
                        preferences: ConfigClient
                    }
                }

                Loader {
                    active: root.visible && root.currentPage === "screen-sharing"
                    sourceComponent: ScreenSharingPage {
                        portal: ScreenPortal { active: SessionLockState.desktopVisible }
                    }
                }

                Loader {
                    active: root.visible && root.currentPage === "authentication"
                    sourceComponent: AuthenticationPage {
                        readiness: AuthenticationReadiness { active: SessionLockState.desktopVisible }
                    }
                }
            }
        }
    }

    Rectangle {
        id: themeTransitionVeil

        objectName: "themeTransitionVeil"
        anchors.fill: parent
        z: 1000
        color: ShellTheme.canvas
        opacity: 0
        visible: opacity > 0

        Accessible.ignored: true

        MouseArea {
            anchors.fill: parent
            enabled: parent.visible
        }

        NumberAnimation {
            id: themeTransitionReveal
            target: themeTransitionVeil
            property: "opacity"
            from: 1
            to: 0
            duration: ShellTheme.transitionDuration
            easing.type: Easing.OutCubic
        }
    }

    Connections {
        target: ComponentManagerClient

        function onPackageRemoved(componentId) {
            componentsPage.packageRemovalCompleted(componentId);
        }
    }
}
