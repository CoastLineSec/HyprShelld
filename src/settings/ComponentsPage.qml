pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    readonly property alias navigationViewport: componentsScroll.contentItem

    property var mapSettings: null

    signal filesRequested()
    signal weatherRequested()

    function applicationSection() {
        return categoriesRepeater.itemAt(categories.findIndex(item => item.type === "shell-application"));
    }

    function revealMaps() {
        const card = root.applicationSection()?.mapSection?.item;
        if (!card || !root.visible)
            return;
        componentsScroll.revealTarget(card);
        card.focusProvider();
    }

    function revealWeather() {
        componentsScroll.revealTarget(root.applicationSection()?.weatherButton);
    }

    function revealFiles() {
        componentsScroll.revealTarget(root.applicationSection()?.filesButton);
    }

    property bool managerAvailable: false
    property bool managerBusy: false
    property string managerCatalogDigest: ""
    property var components: []
    property string managerError: ""
    property bool inspectionBusy: false
    property bool packageOperationBusy: false
    property var inspectionReview: ({})
    property string inspectionToken: ""
    property string packageError: ""
    property string pluginFolderPath: ""
    property var pluginFolders: []
    property bool pluginFoldersScanned: false
    property bool folderOperationBusy: false
    property int hiddenFolderCount: 0
    property bool showingHiddenFolders: false
    readonly property bool folderActionsAvailable: managerAvailable && !managerBusy
        && !inspectionBusy && !packageOperationBusy && !folderOperationBusy
        && inspectionToken.length === 0
    property bool configAvailable: false
    property bool configCatalogAvailable: false
    property bool configWritable: false
    property bool configBusy: false
    property string configCatalogDigest: ""
    property var configSnapshot: ({})
    property string pendingComponentId: ""
    property string lastErrorComponentId: ""
    property string configError: ""
    property bool runtimeAvailable: false
    property bool thirdPartySafeMode: false
    property var runtimeStates: []
    property string runtimeRetryBusyComponentId: ""
    property real contentTopMargin: SettingsMetrics.pageTop
    property var settingsComponent: null
    property var removalComponent: null

    readonly property var categories: [
        { type: "bar-widget", title: qsTr("Bar Widgets") },
        { type: "desktop-widget", title: qsTr("Desktop Widgets") },
        { type: "shell-service", title: qsTr("Services") },
        { type: "shell-application", title: qsTr("Shell Applications") }
    ]
    readonly property bool catalogJoinAvailable:
        managerAvailable
        && configAvailable
        && configCatalogAvailable
        && managerCatalogDigest.length > 0
        && managerCatalogDigest === configCatalogDigest
    readonly property string availabilityMessage: {
        if (!managerAvailable)
            return qsTr("The component catalog is unavailable. Installed components remain visible but cannot be changed until it reconnects.");
        if (!configAvailable)
            return qsTr("Component settings are unavailable. Components cannot be enabled or disabled until settings reconnect.");
        if (!configCatalogAvailable)
            return qsTr("The component catalog is not available to the settings service yet. Component changes are temporarily disabled.");
        if (managerCatalogDigest.length === 0
                || configCatalogDigest.length === 0
                || managerCatalogDigest !== configCatalogDigest) {
            return qsTr("The component catalog changed while Settings was loading. Component changes are disabled until both services agree on the current catalog.");
        }
        if (!configWritable)
            return qsTr("Component settings are currently read-only.");
        return "";
    }

    signal componentEnabledRequested(
        string componentId,
        string packageDigest,
        bool enabled
    )
    signal inspectPackageRequested(url packageUrl)
    signal refreshPluginFoldersRequested(bool includeHidden)
    signal inspectPluginFolderRequested(string folder, string packageDigest)
    signal dismissPluginFolderRequested(string folder, string packageDigest)
    signal cancelInspectionRequested()
    signal installInspectedPackageRequested()
    signal packageRemovalRequested(
        string componentId,
        string packageDigest,
        string catalogDigest
    )
    signal componentSettingsRequested(
        string componentId,
        string packageDigest,
        var settings
    )
    signal componentAdoptionRequested(
        string componentId,
        string packageDigest,
        var defaultComponentSettings
    )
    signal componentAddToBarRequested(
        string componentId,
        string packageDigest,
        var defaultComponentSettings
    )
    signal componentRetryRequested(
        string componentId,
        string packageDigest
    )

    function folderName(folder) {
        return String(folder || "").replace(/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/g, "�");
    }

    function folderStateLabel(state) {
        switch (state) {
        case "available": return qsTr("Discovered · Disabled");
        case "update": return qsTr("Different version available");
        case "installed": return qsTr("Installed");
        case "hidden": return qsTr("Hidden · Disabled");
        case "conflict": return qsTr("Conflicting package");
        default: return qsTr("Cannot use this folder");
        }
    }

    function componentsForType(type) {
        return root.listValue(root.components).filter(component =>
            component && typeof component === "object"
                && component.type === type
                && typeof component.id === "string"
                && typeof component.packageDigest === "string"
        ).slice().sort((left, right) => {
            const leftName = left.name || left.id;
            const rightName = right.name || right.id;
            const byName = leftName.localeCompare(rightName);
            return byName !== 0 ? byName : left.id.localeCompare(right.id);
        });
    }

    function listValue(value) {
        if (Array.isArray(value))
            return value.slice();
        if (!value || typeof value.length !== "number")
            return [];
        const result = [];
        for (let index = 0; index < value.length; ++index)
            result.push(value[index]);
        return result;
    }

    function rawConfigRecord(component) {
        if (!component || !root.configSnapshot
                || typeof root.configSnapshot !== "object"
                || Array.isArray(root.configSnapshot)
                || !root.configSnapshot.components
                || typeof root.configSnapshot.components !== "object"
                || Array.isArray(root.configSnapshot.components)) {
            return null;
        }
        const record = root.configSnapshot.components[component.id];
        if (!record || typeof record !== "object" || Array.isArray(record))
            return null;
        return record;
    }

    function configRecord(component) {
        const record = root.rawConfigRecord(component);
        return record !== null
                && record.packageDigest === component.packageDigest
                && typeof record.enabled === "boolean"
            ? record : null;
    }

    function digestMismatch(component) {
        const record = root.rawConfigRecord(component);
        return record !== null
            && record.packageDigest !== component.packageDigest;
    }

    function desiredStateAvailable(component) {
        return root.catalogJoinAvailable
            && root.configRecord(component) !== null;
    }

    function desiredEnabled(component) {
        const record = root.configRecord(component);
        return record !== null && record.enabled;
    }

    function hasPlacement(component) {
        if (root.configRecord(component) === null || !root.configSnapshot
                || typeof root.configSnapshot !== "object"
                || !root.configSnapshot.instances
                || typeof root.configSnapshot.instances !== "object"
                || Array.isArray(root.configSnapshot.instances)) {
            return false;
        }
        const instanceIds = Object.keys(root.configSnapshot.instances).filter(
            instanceId => {
                const instance = root.configSnapshot.instances[instanceId];
                return instance && typeof instance === "object"
                    && !Array.isArray(instance)
                    && instance.componentId === component.id
                    && instance.enabled === true;
            }
        );
        if (instanceIds.length === 0 || !root.configSnapshot.layouts
                || typeof root.configSnapshot.layouts !== "object"
                || Array.isArray(root.configSnapshot.layouts)
                || !root.configSnapshot.layouts.bars
                || typeof root.configSnapshot.layouts.bars !== "object"
                || Array.isArray(root.configSnapshot.layouts.bars)) {
            return false;
        }
        const bars = root.configSnapshot.layouts.bars;
        const declarative = component.origin === "user"
            && component.type === "bar-widget"
            && component.runtime
            && ["declarative-v1", "declarative-area-v1", "declarative-converter-v1"].includes(component.runtime.kind)
            && component.activationSupported !== false;
        const layouts = declarative ? [bars.main] : Object.values(bars);
        return layouts.some(layout => {
            if (!layout || typeof layout !== "object"
                    || Array.isArray(layout) || !layout.regions
                    || typeof layout.regions !== "object"
                    || Array.isArray(layout.regions)) {
                return false;
            }
            return ["start", "center", "end"].some(regionName =>
                root.listValue(layout.regions[regionName]).some(
                    instanceId => instanceIds.includes(instanceId)
                )
            );
        });
    }

    function addToBarVisible(component) {
        return component && (component.origin === "user"
                || (component.origin === "system" && [
                    "io.github.coastlinesec.hyprshelld.bluetooth",
                    "io.github.coastlinesec.hyprshelld.media",
                    "io.github.coastlinesec.hyprshelld.active-window",
                    "io.github.coastlinesec.hyprshelld.keyboard-layout",
                    "io.github.coastlinesec.hyprshelld.keep-awake",
                    "io.github.coastlinesec.hyprshelld.night-light",
                    "io.github.coastlinesec.hyprshelld.scratch-pad",
                    "io.github.coastlinesec.hyprshelld.weather",
                    "io.github.coastlinesec.hyprshelld.privacy-indicator",
                    "io.github.coastlinesec.hyprshelld.system-monitor"
                ].includes(component.id)))
            && component.type === "bar-widget"
            && component.activationSupported !== false
            && !root.digestMismatch(component)
            && !root.hasPlacement(component);
    }

    function adoptPackageVisible(component) {
        return component && component.origin === "user"
            && component.type === "bar-widget"
            && component.activationSupported !== false
            && root.digestMismatch(component);
    }

    function adoptPackageAvailable(component) {
        return root.adoptPackageVisible(component)
            && root.catalogJoinAvailable
            && root.configWritable
            && !root.managerBusy
            && !root.configBusy
            && !root.packageOperationBusy;
    }

    function addToBarAvailable(component) {
        return root.addToBarVisible(component)
            && root.catalogJoinAvailable
            && root.configWritable
            && !root.managerBusy
            && !root.configBusy
            && !root.packageOperationBusy
            && (component.origin === "system" || !root.thirdPartySafeMode);
    }

    function defaultComponentSettings(component) {
        const result = {};
        if (!component)
            return result;
        for (const definition of root.listValue(
            component.settingsDefinitions
        )) {
            if (!definition || definition.scope !== "component"
                    || typeof definition.key !== "string"
                    || !Object.prototype.hasOwnProperty.call(
                        definition, "defaultValue"
                    )) {
                continue;
            }
            result[definition.key] = definition.defaultValue;
        }
        return result;
    }

    function runtimeState(component) {
        if (!component)
            return null;
        return root.listValue(root.runtimeStates).find(state => state
            && state.componentId === component.id
            && state.packageDigest === component.packageDigest) || null;
    }

    function quarantined(component) {
        const state = root.runtimeState(component);
        return state !== null && state.state === "quarantined";
    }

    function runtimeFailureDescription(reason) {
        switch (reason) {
        case "timeout":
            return qsTr("The trusted renderer did not stabilize in time.");
        case "incomplete-startup":
            return qsTr("Activation was interrupted before it completed.");
        case "render-failed":
            return qsTr("The trusted renderer could not create this widget.");
        case "protocol-invalid":
            return qsTr("The runtime rejected invalid activation data.");
        default:
            return "";
        }
    }

    function toggleAvailable(component) {
        return root.desiredStateAvailable(component)
            && component.activationSupported !== false
            && root.configWritable
            && !root.managerBusy
            && !root.packageOperationBusy
            && !root.configBusy
            && !(component.origin === "user"
                && root.thirdPartySafeMode);
    }

    function inspectionReviewAvailable() {
        return root.inspectionReview
            && typeof root.inspectionReview === "object"
            && !Array.isArray(root.inspectionReview)
            && Object.keys(root.inspectionReview).length > 0;
    }

    function statusText(component) {
        if (!root.catalogJoinAvailable)
            return qsTr("Unavailable");
        const record = root.configRecord(component);
        if (component.origin === "user"
                && component.activationSupported !== false
                && root.thirdPartySafeMode) {
            return qsTr("Temporarily disabled while third-party runtime safe mode is active.");
        }
        if (record === null && component.origin === "user") {
            if (root.digestMismatch(component))
                return qsTr("A different package version is installed. Using it resets this widget's settings to the installed defaults and keeps it disabled.");
            if (component.activationSupported === false) {
                return component.compatibilityReason
                    ? qsTr("Installed disabled. %1").arg(
                        component.compatibilityReason
                    )
                    : qsTr("Installed disabled. This shell cannot activate it.");
            }
            if (root.addToBarVisible(component))
                return qsTr("Installed disabled. Add it to the bar when you're ready.");
            return qsTr("Installed disabled. Review it before enabling.");
        }
        if (record === null && root.addToBarVisible(component))
            return qsTr("Available to add to your bar.");
        if (record === null)
            return qsTr("Configuration does not match the installed package.");
        if (component.origin === "user"
                && component.activationSupported === false) {
            return component.compatibilityReason
                ? qsTr("Installed disabled. %1").arg(
                    component.compatibilityReason
                )
                : qsTr("Installed disabled. This shell cannot activate it.");
        }
        const runtime = root.runtimeState(component);
        if (runtime !== null && runtime.state === "quarantined") {
            const detail = root.runtimeFailureDescription(runtime.reason);
            return detail.length > 0
                ? qsTr("Disabled because activation did not complete. %1").arg(
                    detail
                )
                : qsTr("Disabled because activation did not complete. You can try it again when ready.");
        }
        if (root.addToBarVisible(component)) {
            return qsTr("Configured but not on the bar.");
        }
        if (component.origin === "user" && !record.enabled)
            return qsTr("Installed disabled. Review it before enabling.");
        return record.enabled ? qsTr("Enabled") : qsTr("Disabled");
    }

    function openComponentSettings(component) {
        const record = root.configRecord(component);
        if (!component || component.origin !== "user"
                || component.type === "shell-application"
                || !root.catalogJoinAvailable || !root.configWritable
                || root.managerBusy || root.configBusy
                || root.packageOperationBusy) {
            return;
        }
        root.settingsComponent = component;
        genericSettings.begin(
            component,
            record && record.settings ? record.settings : {}
        );
        componentSettingsDialog.open();
    }

    function requestComponentRemoval(component) {
        if (!component || component.origin !== "user"
                || component.removable !== true) {
            return;
        }
        root.removalComponent = component;
        componentRemovalDialog.open();
    }

    function packageRemovalCompleted(componentId) {
        if (root.removalComponent
                && root.removalComponent.id === componentId) {
            componentRemovalDialog.close();
            root.removalComponent = null;
        }
    }

    function inspectSelectedPackage(packageUrl) {
        root.inspectPackageRequested(packageUrl);
    }

    onInspectionTokenChanged: {
        if (root.inspectionToken.length > 0
                && root.inspectionReviewAvailable()) {
            componentReviewDialog.open();
        } else if (!root.packageOperationBusy) {
            componentReviewDialog.close();
        }
    }
    onInspectionReviewChanged: {
        if (root.inspectionToken.length > 0
                && root.inspectionReviewAvailable()) {
            componentReviewDialog.open();
        } else if (!root.packageOperationBusy) {
            componentReviewDialog.close();
        }
    }

    background: Rectangle {
        color: root.palette.window
    }

    SettingsScrollView {
        id: componentsScroll
        objectName: "componentsScrollView"
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            x: Math.max(SettingsMetrics.pageInset, (root.width - width) / 2)
            y: root.contentTopMargin
            width: Math.max(0, Math.min(root.width - 2 * SettingsMetrics.pageInset, 980))
            spacing: SettingsMetrics.sectionGap

            RowLayout {
                Layout.fillWidth: true
                spacing: 18

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Label {
                        text: qsTr("Components")
                        color: root.palette.windowText
                        font.pixelSize: SettingsMetrics.titleSize
                        font.weight: SettingsMetrics.titleWeight
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Choose which built-in and third-party shell features are available. Built-in feature settings stay in their natural Settings pages.")
                        color: root.palette.placeholderText
                        font.pixelSize: 14
                        wrapMode: Text.Wrap
                    }
                }

                ShellButton {
                    objectName: "installComponent"
                    text: root.inspectionBusy
                        ? qsTr("Inspecting…") : qsTr("Install from file…")
                    enabled: root.managerAvailable
                        && !root.managerBusy
                        && !root.inspectionBusy
                        && !root.packageOperationBusy && !root.folderOperationBusy
                    Accessible.name: qsTr("Install a third-party component from a local file")
                    onClicked: componentFileDialog.open()
                }
            }

            Frame {
                objectName: "componentsAvailabilityWarning"
                Layout.fillWidth: true
                visible: root.availabilityMessage.length > 0
                    || root.managerError.length > 0
                padding: 16

                background: Rectangle {
                    color: ShellTheme.warningContainer
                    radius: 12
                    border.color: ShellTheme.warningOutline
                }

                Label {
                    anchors.fill: parent
                    text: root.availabilityMessage.length > 0
                        ? root.availabilityMessage : root.managerError
                    color: ShellTheme.warningContainerForeground
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            Frame {
                objectName: "componentRuntimeSafeModeWarning"
                Layout.fillWidth: true
                visible: root.thirdPartySafeMode
                padding: 16

                background: Rectangle {
                    color: ShellTheme.warningContainer
                    radius: 12
                    border.color: ShellTheme.warningOutline
                }

                Label {
                    anchors.fill: parent
                    text: qsTr("Third-party components are temporarily disabled because their runtime recovery data could not be trusted. Built-in features remain available.")
                    color: ShellTheme.warningContainerForeground
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            Frame {
                objectName: "componentPackageWarning"
                Layout.fillWidth: true
                visible: root.packageError.length > 0
                    && root.inspectionToken.length === 0
                padding: 16

                background: Rectangle {
                    color: ShellTheme.errorContainer
                    radius: 12
                    border.color: ShellTheme.errorOutline
                }

                Label {
                    anchors.fill: parent
                    text: root.packageError
                    color: ShellTheme.errorContainerForeground
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8

                RowLayout {
                    Layout.fillWidth: true
                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Plugin folders")
                        font.pixelSize: SettingsMetrics.headingSize
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    ShellButton {
                        objectName: "refreshPluginFolders"
                        text: root.folderOperationBusy ? qsTr("Working…") : qsTr("Refresh")
                        enabled: root.folderActionsAvailable
                        Accessible.name: qsTr("Refresh plugin folders")
                        onClicked: root.refreshPluginFoldersRequested(false)
                    }
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("Place a plugin folder containing manifest.json in this inbox, then refresh to review it. The first refresh creates the inbox.")
                    color: root.palette.placeholderText
                    wrapMode: Text.Wrap
                }
                TextEdit {
                    objectName: "pluginFolderPath"
                    Layout.fillWidth: true
                    text: root.pluginFolderPath
                    color: root.palette.text
                    font: root.font
                    readOnly: true
                    selectByMouse: true
                    textFormat: TextEdit.PlainText
                    wrapMode: TextEdit.WrapAnywhere
                    Accessible.name: qsTr("Plugin inbox path")
                }
                ShellButton {
                    objectName: "showHiddenPluginFolders"
                    visible: root.pluginFoldersScanned && root.hiddenFolderCount > 0
                    enabled: root.folderActionsAvailable
                    text: root.showingHiddenFolders ? qsTr("Hide hidden folders")
                        : qsTr("Show hidden folders (%1)").arg(root.hiddenFolderCount)
                    onClicked: root.refreshPluginFoldersRequested(!root.showingHiddenFolders)
                }
                Label {
                    objectName: "pluginFolderEmpty"
                    visible: root.pluginFoldersScanned && root.pluginFolders.length === 0
                    Layout.fillWidth: true
                    text: qsTr("No plugin folders to review.")
                    color: root.palette.placeholderText
                    wrapMode: Text.Wrap
                }
                Repeater {
                    model: root.pluginFolders
                    RowLayout {
                        id: folderRow
                        required property var modelData
                        readonly property string folder: root.folderName(modelData.folder)
                        readonly property bool reviewable: modelData.state === "available"
                            || modelData.state === "update"
                        Layout.fillWidth: true
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 2
                            Label {
                                Layout.fillWidth: true
                                text: folderRow.modelData.name || folderRow.folder
                                font.weight: Font.DemiBold
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                Layout.fillWidth: true
                                text: [root.folderStateLabel(folderRow.modelData.state),
                                    folderRow.modelData.version, folderRow.folder]
                                    .filter(item => item && item.length > 0).join(" · ")
                                color: root.palette.placeholderText
                                textFormat: Text.PlainText
                                wrapMode: Text.WrapAnywhere
                            }
                            Label {
                                Layout.fillWidth: true
                                text: folderRow.modelData.detail || ""
                                visible: text.length > 0
                                textFormat: Text.PlainText
                                wrapMode: Text.Wrap
                            }
                        }
                        ShellButton {
                            objectName: "hidePluginFolder-" + folderRow.folder
                            visible: folderRow.reviewable
                            enabled: root.folderActionsAvailable
                            text: qsTr("Hide this version")
                            Accessible.description: qsTr("Hide this folder version on future refreshes and keep the source files.")
                            onClicked: root.dismissPluginFolderRequested(folderRow.modelData.folder,
                                folderRow.modelData.packageDigest)
                        }
                        ShellButton {
                            objectName: "reviewPluginFolder-" + folderRow.folder
                            visible: folderRow.reviewable || folderRow.modelData.state === "hidden"
                            enabled: root.folderActionsAvailable
                            text: folderRow.modelData.state === "hidden" ? qsTr("Review again…") : qsTr("Review…")
                            Accessible.name: qsTr("Review %1").arg(folderRow.folder)
                            onClicked: root.inspectPluginFolderRequested(folderRow.modelData.folder,
                                folderRow.modelData.packageDigest)
                        }
                    }
                }
            }

            Repeater {
                id: categoriesRepeater
                model: root.categories

                ColumnLayout {
                    required property var modelData
                    property alias mapSection: mapLoader
                    property alias filesButton: filesLink
                    property alias weatherButton: weatherLink

                    Layout.fillWidth: true
                    spacing: 10

                    readonly property var categoryComponents:
                        root.componentsForType(modelData.type)

                    Label {
                        objectName: "componentCategory-" + modelData.type
                        text: modelData.title
                        color: root.palette.text
                        font.pixelSize: SettingsMetrics.headingSize
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    ShellButton {
                        id: filesLink
                        visible: parent.modelData.type === "shell-application"
                        objectName: parent.modelData.type === "shell-application" ? "filesSettingsButton" : ""
                        text: qsTr("Files settings…")
                        onClicked: root.filesRequested()
                    }

                    ShellButton {
                        id: weatherLink
                        visible: parent.modelData.type === "shell-application"
                        objectName: visible ? "weatherSettingsButton" : ""
                        text: qsTr("Weather settings…")
                        onClicked: root.weatherRequested()
                    }

                    Loader {
                        id: mapLoader
                        active: parent.modelData.type === "shell-application" && !!root.mapSettings
                        visible: active
                        Layout.fillWidth: true
                        sourceComponent: MapSettings {
                            settings: root.mapSettings
                        }
                    }

                    Label {
                        Layout.fillWidth: true
                        visible: parent.categoryComponents.length === 0
                        text: qsTr("No components are installed in this category.")
                        color: root.palette.placeholderText
                        font.pixelSize: 13
                    }

                    Repeater {
                        model: parent.categoryComponents

                        ComponentPill {
                            required property var modelData

                            Layout.fillWidth: true
                            component: modelData
                            desiredStateAvailable:
                                root.desiredStateAvailable(modelData)
                            desiredEnabled: root.desiredEnabled(modelData)
                            toggleEnabled: root.toggleAvailable(modelData)
                            pending: root.pendingComponentId === modelData.id
                            packageOperationBusy:
                                root.packageOperationBusy || root.folderOperationBusy
                            configureEnabled:
                                root.catalogJoinAvailable
                                && root.configWritable
                                && !root.managerBusy
                                && !root.configBusy
                                && !root.packageOperationBusy
                            removeEnabled:
                                root.managerAvailable
                                && root.managerCatalogDigest.length > 0
                                && !root.managerBusy
                                && !root.packageOperationBusy
                            adoptPackageVisible:
                                root.adoptPackageVisible(modelData)
                            adoptPackageEnabled:
                                root.adoptPackageAvailable(modelData)
                            addToBarVisible:
                                root.addToBarVisible(modelData)
                            addToBarEnabled:
                                root.addToBarAvailable(modelData)
                            retryVisible: root.quarantined(modelData)
                            retryEnabled: root.runtimeAvailable
                                && !root.thirdPartySafeMode
                                && root.runtimeRetryBusyComponentId.length === 0
                            statusText: root.statusText(modelData)
                            errorText: root.lastErrorComponentId === modelData.id
                                ? root.configError : ""

                            onComponentEnabledRequested: (
                                componentId,
                                packageDigest,
                                enabled
                            ) => root.componentEnabledRequested(
                                componentId,
                                packageDigest,
                                enabled
                            )
                            onConfigureRequested: component =>
                                root.openComponentSettings(component)
                            onRemoveRequested: component =>
                                root.requestComponentRemoval(component)
                            onAdoptPackageRequested: component =>
                                root.componentAdoptionRequested(
                                    component.id,
                                    component.packageDigest,
                                    root.defaultComponentSettings(component)
                                )
                            onAddToBarRequested: component =>
                                root.componentAddToBarRequested(
                                    component.id,
                                    component.packageDigest,
                                    root.defaultComponentSettings(component)
                                )
                            onRetryRequested: component =>
                                root.componentRetryRequested(
                                    component.id,
                                    component.packageDigest
                                )
                        }
                    }
                }
            }

            Item {
                Layout.preferredHeight: 12
            }
        }
    }

    FileDialog {
        id: componentFileDialog

        objectName: "componentInstallFileDialog"
        title: qsTr("Choose a HyprShelld component")
        fileMode: FileDialog.OpenFile
        nameFilters: [
            qsTr("HyprShelld components (*.hyprshelld-component)"),
            qsTr("All files (*)")
        ]
        onAccepted: root.inspectSelectedPackage(selectedFile)
    }

    ComponentReviewDialog {
        id: componentReviewDialog

        review: root.inspectionReview
        inspectionToken: root.inspectionToken
        operationBusy: root.packageOperationBusy
        errorText: root.packageError

        onCancelRequested: {
            close();
            root.cancelInspectionRequested();
        }
        onInstallRequested: root.installInspectedPackageRequested()
    }

    SettingsDialog {
        id: componentSettingsDialog

        objectName: "componentSettingsDialog"
        title: root.settingsComponent && root.settingsComponent.name
            ? qsTr("Configure %1").arg(root.settingsComponent.name)
            : qsTr("Configure component")
        modal: true
        width: Math.min(720, root.width - 48)
        height: Math.min(720, root.height - 48)
        standardButtons: Dialog.Close

        contentItem: SettingsScrollView {
            clip: true
            contentWidth: availableWidth

            GenericComponentSettings {
                id: genericSettings

                width: parent.width
                controlsEnabled: root.settingsComponent !== null
                    && root.configWritable
                    && !root.configBusy
                    && !root.packageOperationBusy
                saving: root.settingsComponent !== null
                    && root.pendingComponentId
                        === root.settingsComponent.id
                errorText: root.settingsComponent !== null
                        && root.lastErrorComponentId
                            === root.settingsComponent.id
                    ? root.configError : ""

                onSettingsRequested: settings => {
                    if (!root.settingsComponent)
                        return;
                    root.componentSettingsRequested(
                        root.settingsComponent.id,
                        root.settingsComponent.packageDigest,
                        settings
                    );
                    componentSettingsDialog.close();
                }
            }
        }

        onClosed: root.settingsComponent = null
    }

    SettingsDialog {
        id: componentRemovalDialog

        objectName: "componentRemovalDialog"
        title: qsTr("Remove third-party component?")
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        closePolicy: root.packageOperationBusy ? Popup.NoAutoClose : Popup.CloseOnEscape
        width: Math.min(520, parent ? parent.width - 48 : 520)
        onOpened: cancelRemovalButton.forceActiveFocus(Qt.PopupFocusReason)
        standardButtons: Dialog.NoButton

        contentItem: ColumnLayout {
            spacing: 12

            Label {
                Layout.fillWidth: true
                text: root.removalComponent && root.removalComponent.name
                    ? qsTr("Remove %1 from HyprShelld?").arg(
                        root.removalComponent.name
                    ) : qsTr("Remove this component from HyprShelld?")
                color: root.palette.text
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Removing the component clears its enablement and grants. Its preferences and placements are kept. Matching plugin folders stay hidden on refresh. Your original files stay where they are.")
                color: root.palette.placeholderText
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            RowLayout {
                Layout.fillWidth: true

                Item { Layout.fillWidth: true }

                ShellButton {
                    id: cancelRemovalButton
                    objectName: "cancelComponentRemoval"
                    text: qsTr("Cancel")
                    Accessible.name: text
                    enabled: !root.packageOperationBusy
                    KeyNavigation.tab: confirmRemovalButton
                    onClicked: componentRemovalDialog.reject()
                }

                ShellButton {
                    id: confirmRemovalButton
                    objectName: "confirmComponentRemoval"
                    Accessible.name: text
                    KeyNavigation.backtab: cancelRemovalButton
                    text: root.packageOperationBusy
                        ? qsTr("Removing…") : qsTr("Remove")
                    enabled: root.removalComponent !== null
                        && !root.packageOperationBusy && !root.folderOperationBusy
                    highlighted: true
                    onClicked: {
                        const component = root.removalComponent;
                        if (!component)
                            return;
                        root.packageRemovalRequested(
                            component.id,
                            component.packageDigest,
                            root.managerCatalogDigest
                        );
                    }
                }
            }
        }

        onClosed: {
            if (!root.packageOperationBusy)
                root.removalComponent = null;
        }
    }
}
