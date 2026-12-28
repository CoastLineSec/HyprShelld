pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    property var desktop: null

    required property var configuration
    required property var runtime
    required property var screenPicker
    property bool active: false
    property int layoutDirection: Application.layoutDirection
    property var draft: defaults()
    property var trustedSettings: defaults()
    property string draftRevision: ""
    property bool initialized: false
    property bool externalChangeWhileEditing: false
    property bool saving: false
    property var submittedSettings: null
    property string localError: ""
    property string saveNotice: ""
    property string editorMode: "dark"
    property string pickerRole: ""
    property string pickerMode: "dark"
    property bool pickerSeed: false
    property int editGeneration: 0
    property int pickerGeneration: -1
    property string imageMode: "light"
    property int imageGeneration: -1
    property var previewSources: ({})
    property string previewSourceKey: ""
    property string requestedPreviewKey: ""
    property string previewError: ""

    readonly property var savedSettings: configuration.colorsSettings
    readonly property string savedRevision: configuration.revisionToken
    readonly property bool configAvailable: configuration.available && configuration.colorsSupported
    readonly property bool draftDirty: initialized && !same(draft, trustedSettings)
    readonly property bool controlsEnabled: configAvailable && !configuration.busy && !saving && !externalChangeWhileEditing
    readonly property bool pickerEditable: configAvailable && !saving && !externalChangeWhileEditing
    readonly property string draftIssue: ColorPalette.validate(draft)
    readonly property bool saveEnabled: controlsEnabled && draftDirty && draftIssue.length === 0
    readonly property string sourceKey: JSON.stringify([draft.source, draft.wallpaper, configuration.wallpaperSettings])
    readonly property var resolution: ColorPalette.resolve(draft, previewSourceKey === sourceKey ? previewSources : ({}))
    readonly property var previewPalettes: resolution.palettes || ColorPalette.defaultPalettes
    readonly property var contrastLabels: (resolution.warnings || []).map(value => {
        const parts = value.split(":");
        const role = ColorPalette.roles.find(entry => entry.id === parts[1]);
        return (parts[0] === "light" ? qsTr("Light") : qsTr("Dark")) + " · " + (role ? role.label : parts[1]);
    })
    readonly property string serviceError: configuration.lastErrorOperation === "colors" || configuration.lastErrorOperation === "recent-colors" ? configuration.lastErrorMessage : ""
    readonly property string attentionStatus: !initialized ? "" : !configAvailable ? "unavailable"
        : externalChangeWhileEditing ? "conflict" : localError || serviceError
    readonly property var recentColorStrings: (configuration.recentColors || []).map(value => ColorPalette.valueColor(value))
    readonly property var selectedOverrides: draft.overrides[editorMode]
    readonly property var sourceKinds: ["preset", "wallpaper", "custom"]
    readonly property var wallpaperKinds: ["default", "connector", "images"]

    signal backRequested()

    objectName: "colorsPage"
    padding: 0
    background: Rectangle { color: "transparent" }
    LayoutMirroring.enabled: layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    palette.window: ShellTheme.card
    palette.windowText: ShellTheme.onSurface
    palette.base: ShellTheme.floating
    palette.text: ShellTheme.onSurface
    palette.placeholderText: ShellTheme.onSurfaceMuted
    palette.button: ShellTheme.floating
    palette.buttonText: ShellTheme.onSurface
    palette.highlight: ShellTheme.primary
    palette.highlightedText: ShellTheme.primaryForeground

    function defaults() {
        return {source: "preset", preset: "hsd", custom: {light: "#007d84", dark: "#40e1d1"},
            wallpaper: {source: "default", connector: "", lightPath: "", darkPath: ""},
            overrides: {light: {}, dark: {}}};
    }
    function copy(value) { return JSON.parse(JSON.stringify(value)); }
    function canonical(value) {
        if (Array.isArray(value)) return value.map(canonical);
        if (value !== null && typeof value === "object") {
            const result = {};
            Object.keys(value).sort().forEach(key => result[key] = canonical(value[key]));
            return result;
        }
        return value;
    }
    function same(left, right) { return JSON.stringify(canonical(left)) === JSON.stringify(canonical(right)); }
    function palettePending(mode: string): bool {
        if (!draftDirty) return false;
        // The source and its selector are shared. Seeds, image paths and overrides belong to one mode.
        return draft.source !== trustedSettings.source
            || draft.preset !== trustedSettings.preset
            || draft.wallpaper.source !== trustedSettings.wallpaper.source
            || draft.wallpaper.connector !== trustedSettings.wallpaper.connector
            || draft.wallpaper[mode + "Path"] !== trustedSettings.wallpaper[mode + "Path"]
            || draft.custom[mode] !== trustedSettings.custom[mode]
            || !same(draft.overrides[mode], trustedSettings.overrides[mode]);
    }
    function observeAuthority() {
        if (!configAvailable) return;
        if (!initialized || !draftDirty || (saving && submittedSettings && same(savedSettings, submittedSettings))) {
            if (initialized && !same(savedSettings, trustedSettings) && !saving) {
                saveNotice = "";
                ++editGeneration;
                colorPicker.close();
                if (screenPicker.busy) screenPicker.cancel();
            }
            trustedSettings = copy(savedSettings);
            draft = copy(savedSettings);
            draftRevision = savedRevision;
            externalChangeWhileEditing = false;
            initialized = true;
            return;
        }
        if (same(savedSettings, trustedSettings)) {
            // Recents and unrelated settings share Config1's revision but do
            // not conflict with a Colors draft whose saved base is unchanged.
            draftRevision = savedRevision;
        } else {
            externalChangeWhileEditing = true;
            ++editGeneration;
            colorPicker.close();
            if (screenPicker.busy) screenPicker.cancel();
        }
    }
    function edit(value) {
        if (!pickerEditable) return;
        draft = copy(value);
        ++editGeneration;
        localError = "";
        saveNotice = "";
    }
    function selectSource(id) {
        if (!sourceKinds.includes(id)) return;
        const changed = copy(draft); changed.source = id; edit(changed);
    }
    function selectPreset(id) {
        if (!ColorPalette.presets.some(value => value.id === id)) return;
        const changed = copy(draft); changed.preset = id; edit(changed);
    }
    function setWallpaperSource(id) {
        if (!wallpaperKinds.includes(id)) return;
        const changed = copy(draft); changed.wallpaper.source = id; edit(changed);
    }
    function setConnector(value) {
        const changed = copy(draft); changed.wallpaper.connector = value; edit(changed);
    }
    function choosePath(mode, path) {
        if (!["light", "dark"].includes(mode)) return;
        const changed = copy(draft); changed.wallpaper[mode + "Path"] = path; edit(changed);
    }
    function discard() {
        if (!configAvailable || saving || configuration.busy) return;
        draft = copy(savedSettings);
        trustedSettings = copy(savedSettings);
        draftRevision = savedRevision;
        initialized = true;
        externalChangeWhileEditing = false;
        localError = "";
        saveNotice = "";
        ++editGeneration;
    }
    function save() {
        if (!saveEnabled) return;
        observeAuthority();
        if (!saveEnabled || savedRevision !== draftRevision) return;
        localError = "";
        saveNotice = "";
        submittedSettings = copy(draft);
        saving = true;
        configuration.setColors(copy(draft), draftRevision);
    }
    function resetAll() {
        if (!controlsEnabled) return;
        observeAuthority();
        if (!controlsEnabled) return;
        submittedSettings = defaults();
        saving = true;
        localError = "";
        saveNotice = "";
        configuration.resetColors(draftRevision);
    }
    function resetMode() {
        const changed = copy(draft); changed.overrides[editorMode] = {}; edit(changed);
    }
    function clearOverride(id) {
        const changed = copy(draft); delete changed.overrides[editorMode][id]; edit(changed);
    }
    function valueFor(mode, role) {
        const palette = previewPalettes[mode] || ColorPalette.defaultPalettes[mode];
        return palette[role] || "#808080";
    }
    function openColor(mode, role, seed) {
        if (!controlsEnabled || !active || !["light", "dark"].includes(mode)) return;
        const definition = ColorPalette.roles.find(value => value.id === role);
        if (!seed && !definition) return;
        pickerMode = mode;
        pickerRole = role;
        pickerSeed = seed;
        pickerGeneration = editGeneration;
        colorPicker.allowAlpha = seed ? false : definition.alphaAllowed;
        colorPicker.begin(seed ? draft.custom[mode] : valueFor(mode, role));
    }
    function acceptColor(value) {
        if (!pickerEditable || !active || pickerGeneration !== editGeneration) return;
        const changed = copy(draft);
        const color = ColorPalette.colorValue(value);
        if (pickerSeed) changed.custom[pickerMode] = color.rgb;
        else changed.overrides[pickerMode][pickerRole] = color;
        edit(changed);
        recordRecent(value);
    }
    function recordRecent(value) {
        if (configAvailable)
            configuration.rememberColor(ColorPalette.colorValue(value));
    }
    function refreshPreview(force) {
        if (!runtime) return;
        if (!active || !initialized || draft.source !== "wallpaper" || !runtime.available) {
            runtime.cancelPreview();
            requestedPreviewKey = "";
            return;
        }
        if (!force && requestedPreviewKey === sourceKey) return;
        requestedPreviewKey = sourceKey;
        previewSourceKey = "";
        previewSources = ({});
        previewError = "";
        if (draftIssue.length === 0) runtime.requestPreview(copy(draft));
    }
    function receivePreview() {
        if (!active || requestedPreviewKey !== sourceKey || runtime.previewBusy) return;
        const result = runtime.previewResult || {};
        previewSources = result.sources || {};
        previewSourceKey = requestedPreviewKey;
        previewError = result.error || result.errorMessage || "";
    }
    function chooseImage(mode) {
        if (!controlsEnabled || !active) return;
        imageMode = mode;
        imageGeneration = editGeneration;
        imageDialog.open();
    }
    function revealAttentionStatus() {
        if (!active || attentionStatus.length === 0) return;
        Qt.callLater(() => {
            if (!root || !root.active || root.attentionStatus.length === 0) return;
            contentColumn.ensurePolished();
            statusCard.ensurePolished();
            const view = scroll.contentItem;
            view.contentY = Math.max(0, statusCard.mapToItem(view.contentItem, 0, 0).y - 12);
        });
    }

    onSavedSettingsChanged: Qt.callLater(observeAuthority)
    onSavedRevisionChanged: Qt.callLater(observeAuthority)
    onConfigAvailableChanged: {
        if (configAvailable) Qt.callLater(observeAuthority);
        else {
            ++editGeneration;
            colorPicker.close();
            if (screenPicker.busy) screenPicker.cancel();
        }
    }
    onAttentionStatusChanged: revealAttentionStatus()
    onSourceKeyChanged: Qt.callLater(() => refreshPreview(false))
    onActiveChanged: {
        if (active) {
            refreshPreview(false);
            revealAttentionStatus();
        }
        else {
            ++editGeneration;
            colorPicker.close();
            imageDialog.close();
            resetDialog.close();
            if (screenPicker.busy) screenPicker.cancel();
            runtime.cancelPreview();
            requestedPreviewKey = "";
        }
    }
    Component.onCompleted: { observeAuthority(); refreshPreview(false); }
    Component.onDestruction: { if (runtime) runtime.cancelPreview(); if (screenPicker && screenPicker.busy) screenPicker.cancel(); }

    Connections {
        target: root.configuration
        function onColorsMutationFinished(success, revisionToken) {
            if (!root.saving) return;
            if (success) {
                root.observeAuthority();
                root.saveNotice = qsTr("Colors saved. Wallpaper analysis may continue in the background.");
            } else {
                root.localError = root.configuration.lastErrorMessage || qsTr("Colors could not be saved. Your draft is preserved.");
            }
            root.saving = false;
            root.submittedSettings = null;
            Qt.callLater(root.observeAuthority);
        }
    }
    Connections {
        target: root.runtime
        function onAvailableChanged() { root.requestedPreviewKey = ""; root.refreshPreview(false); }
        function onSourcesChanged() { root.refreshPreview(true); }
        function onPreviewResultChanged() { root.receivePreview(); }
        function onPreviewBusyChanged() { if (!root.runtime.previewBusy) root.receivePreview(); }
    }
    Connections {
        target: root.screenPicker
        function onPicked(color) {
            if (root.active && root.pickerEditable && root.pickerGeneration === root.editGeneration)
                colorPicker.applySample(color);
        }
        function onCancelled() {
            if (root.active && root.pickerEditable && root.pickerGeneration === root.editGeneration)
                colorPicker.resume();
        }
        function onFailed() {
            if (root.active && root.pickerEditable && root.pickerGeneration === root.editGeneration) {
                colorPicker.errorMessage = root.screenPicker.errorMessage;
                colorPicker.resume();
            }
        }
    }

    ColorPicker {
        id: colorPicker
        parent: Overlay.overlay
        layoutDirection: root.layoutDirection
        recentColors: root.recentColorStrings
        onColorAccepted: color => root.acceptColor(color)
        onCopyRequested: (text, color) => {
            if (root.active && root.pickerGeneration === root.editGeneration) {
                if (root.runtime.copyText(text)) {
                    colorPicker.errorMessage = "";
                    root.recordRecent(color);
                } else
                    colorPicker.errorMessage = qsTr("The color could not be copied. No recent color was saved.");
            }
        }
        onScreenPickRequested: {
            if (root.active && root.pickerEditable && root.pickerGeneration === root.editGeneration)
                root.screenPicker.start();
        }
    }
    FileDialog {
        id: imageDialog
        objectName: "colorsFileDialog"
        title: root.imageMode === "light" ? qsTr("Choose a light color-source image") : qsTr("Choose a dark color-source image")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("PNG and JPEG images (*.png *.jpg *.jpeg *.PNG *.JPG *.JPEG)")]
        onAccepted: {
            if (!root.active || !root.controlsEnabled || root.imageGeneration !== root.editGeneration) return;
            const path = root.runtime.localFilePath(selectedFile);
            if (path.length > 0) root.choosePath(root.imageMode, path);
            else root.localError = qsTr("Choose a local PNG or JPEG image.");
        }
    }
    SettingsDialog {
        id: resetDialog
        objectName: "colorsResetDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, root.width - 24)
        implicitHeight: 270
        height: Math.min(implicitHeight, parent ? parent.height - 24 : implicitHeight)
        modal: true
        title: qsTr("Reset colors?")
        standardButtons: Dialog.Cancel | Dialog.Reset
        closePolicy: Popup.CloseOnEscape
        contentItem: Label {
            text: qsTr("Restore HyprShelld's default palette and clear color overrides. Recent colors, wallpapers, appearance mode and other theme settings stay unchanged.")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
        }
        onReset: { root.resetAll(); close(); }
    }

    component Card: Frame {
        Layout.fillWidth: true
        padding: SettingsMetrics.sectionPadding
        background: SettingsSectionBackground {}
    }
    component Heading: Label {
        Layout.fillWidth: true
        font.pixelSize: SettingsMetrics.headingSize
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        wrapMode: Text.Wrap
    }
    component Description: Label {
        Layout.fillWidth: true
        font.pixelSize: 12
        color: ShellTheme.onSurfaceMuted
        wrapMode: Text.Wrap
        textFormat: Text.PlainText
    }
    component ModePreview: Frame {
        id: modePreview
        required property string mode
        objectName: "colorsPreviewCard-" + mode
        readonly property var colors: root.previewPalettes[mode] || ColorPalette.defaultPalettes[mode]
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.fillHeight: true
        padding: 15
        background: Rectangle { radius: 14; color: modePreview.colors.canvas; border.color: modePreview.colors.outline }
        contentItem: ColumnLayout {
            spacing: 12
            DesktopMiniature {
                objectName: "colorsDesktop-" + modePreview.mode
                Layout.fillWidth: true
                Layout.preferredHeight: visible ? Math.max(110, Math.min(200, width / Math.max(0.1, ratio))) : 0
                visible: !!root.desktop && root.active
                mode: modePreview.mode
                desktop: root.desktop
            }
            Label { text: modePreview.mode === "light" ? qsTr("Light palette") : qsTr("Dark palette"); color: modePreview.colors.onSurface; font.weight: Font.DemiBold; wrapMode: Text.Wrap; Layout.fillWidth: true }
            RowLayout {
                Layout.fillWidth: true
                Repeater {
                    model: ["primary", "companion", "secondary", "tertiary"]
                    delegate: Rectangle {
                        required property string modelData
                        Layout.fillWidth: true
                        implicitHeight: 31
                        radius: 8
                        color: modePreview.colors[modelData]
                        Accessible.name: modelData + " " + String(color)
                    }
                }
            }
            Rectangle {
                Layout.fillWidth: true
                implicitHeight: sampleText.implicitHeight + 24
                radius: 10
                color: modePreview.colors.primaryContainer
                Label { id: sampleText; anchors.fill: parent; anchors.margins: 12; text: qsTr("A calmer desktop, in your colors."); color: modePreview.colors.onPrimaryContainer; wrapMode: Text.Wrap; font.pixelSize: 12 }
            }
            Description {
                objectName: "colorsPreviewCaption-" + modePreview.mode
                text: root.palettePending(modePreview.mode) ? qsTr("Preview only until saved") : ""
                // Reserve the opposite caption row only when the cards are side by side.
                visible: text.length > 0 || (root.draftDirty && previewGrid.columns === 2)
                Accessible.ignored: text.length === 0
                Layout.fillHeight: true
                color: modePreview.colors.onSurfaceMuted
            }
        }
    }

    SettingsScrollView {
        id: scroll
        objectName: "colorsOptionsScrollView"
        anchors.fill: parent
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        ColumnLayout {
            id: contentColumn
            width: Math.max(0, Math.min(scroll.availableWidth - 2 * SettingsMetrics.pageInset, 980))
            x: (scroll.availableWidth - width) / 2
            spacing: SettingsMetrics.sectionGap
            RowLayout {
                Layout.fillWidth: true
                Layout.topMargin: root.desktop ? 8 : SettingsMetrics.pageTop
                Heading {
                    text: qsTr("Colors")
                    color: ShellTheme.onBackground
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                    Accessible.role: Accessible.Heading
                }
                ShellAction {
                    objectName: "colorsBackButton"
                    glyph: "arrow-left"
                    text: qsTr("Appearance")
                    hint: qsTr("Back to Appearance")
                    onClicked: root.backRequested()
                }
            }
            Description { text: qsTr("Choose a preset, sample a wallpaper or build a custom palette for the shell and apps.") }
            Card {
                id: statusCard
                objectName: "colorsStatusCard"
                visible: !root.configAvailable || root.externalChangeWhileEditing || root.localError.length > 0 || root.serviceError.length > 0 || root.saveNotice.length > 0
                contentItem: ColumnLayout {
                    spacing: 10
                    Label {
                        objectName: "colorsStatusText"
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        color: root.configAvailable && !root.externalChangeWhileEditing && root.localError.length === 0 && root.serviceError.length === 0 ? ShellTheme.success : ShellTheme.warning
                        text: !root.configAvailable ? qsTr("Saved color preferences are unavailable. Your draft is retained until the settings service returns.") : root.externalChangeWhileEditing ? qsTr("Colors were changed elsewhere. Load the saved colors before editing again; your draft has not been overwritten.") : root.localError || root.serviceError || root.saveNotice
                    }
                    ShellButton { objectName: "colorsLoadSavedButton"; visible: root.externalChangeWhileEditing; text: qsTr("Load saved colors"); implicitHeight: 44; enabled: root.configAvailable && !root.configuration.busy; onClicked: root.discard() }
                }
            }
            Card {
                contentItem: ColumnLayout {
                    spacing: 14
                    Heading { text: qsTr("Palette source") }
                    SettingsSelectRow {
                        Layout.fillWidth: true
                        title: qsTr("Generate colors from")
                        description: qsTr("Switching sources keeps your other choices and overrides.")
                        model: [qsTr("Preset"), qsTr("Wallpaper"), qsTr("Custom color")]
                        currentIndex: root.sourceKinds.indexOf(root.draft.source)
                        enabled: root.controlsEnabled
                        controlObjectName: "colorsSourceCombo"
                        onValueModified: index => root.selectSource(root.sourceKinds[index])
                    }
                    Flow {
                        visible: root.draft.source === "preset"
                        Layout.fillWidth: true
                        spacing: 8
                        Repeater {
                            model: ColorPalette.presets
                            delegate: ShellButton {
                                required property var modelData
                                objectName: "colorsPreset_" + modelData.id
                                text: modelData.label
                                checkable: true
                                checked: root.draft.preset === modelData.id
                                enabled: root.controlsEnabled
                                implicitHeight: 44
                                onClicked: root.selectPreset(modelData.id)
                            }
                        }
                    }
                    ColumnLayout {
                        visible: root.draft.source === "wallpaper"
                        Layout.fillWidth: true
                        spacing: 12
                        SettingsSelectRow {
                            Layout.fillWidth: true
                            title: qsTr("Color-source image")
                            description: qsTr("Reads the original image, not the rendered screen. Wallpaper management may remain off.")
                            model: [qsTr("Configured default"), qsTr("Configured display"), qsTr("Choose images")]
                            currentIndex: root.wallpaperKinds.indexOf(root.draft.wallpaper.source)
                            controlObjectName: "colorsWallpaperSourceCombo"
                            enabled: root.controlsEnabled
                            onValueModified: index => root.setWallpaperSource(root.wallpaperKinds[index])
                        }
                        ShellTextField {
                            objectName: "colorsConnectorField"
                            Layout.fillWidth: true
                            implicitHeight: 44
                            visible: root.draft.wallpaper.source === "connector"
                            enabled: root.controlsEnabled
                            placeholderText: qsTr("Display connector, for example DP-1")
                            text: root.draft.wallpaper.connector
                            Accessible.name: qsTr("Configured wallpaper display connector")
                            onTextEdited: root.setConnector(text)
                        }
                        Description { visible: root.draft.wallpaper.source === "connector"; text: qsTr("Uses this display's configured assignment, or its configured default fallback. It never follows the focused or first display.") }
                        Repeater {
                            model: root.draft.wallpaper.source === "images" ? ["light", "dark"] : []
                            delegate: ColumnLayout {
                                required property string modelData
                                Layout.fillWidth: true
                                Description { text: root.draft.wallpaper[modelData + "Path"] || (modelData === "light" ? qsTr("No light image chosen") : qsTr("No dark image chosen")); wrapMode: Text.WrapAnywhere }
                                ShellButton {
                                    Layout.fillWidth: true
                                    objectName: "colorsChoose_" + modelData
                                    implicitHeight: 44
                                    enabled: root.controlsEnabled
                                    text: modelData === "light" ? qsTr("Choose light image…") : qsTr("Choose dark image…")
                                    onClicked: root.chooseImage(modelData)
                                }
                            }
                        }
                        Description {
                            text: !root.runtime.available ? qsTr("Color analysis is unavailable. Preferences can still be saved.") : root.runtime.previewBusy ? qsTr("Analyzing the selected images…") : root.previewError || (root.resolution.sourceReady ? qsTr("Source colors ready. Both appearance palettes use the same color formula.") : root.resolution.sourceError || qsTr("Choose source images to preview their colors."))
                            color: root.previewError.length > 0 ? ShellTheme.warning : ShellTheme.onSurfaceMuted
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            Repeater {
                                model: root.previewSourceKey === root.sourceKey && root.previewSources.light ? (root.previewSources.light.swatches || []).slice(0, 8) : []
                                delegate: Rectangle {
                                    required property var modelData
                                    width: 34
                                    height: 34
                                    radius: 9
                                    color: ColorPalette.valueColor(modelData.color)
                                    border.color: ShellTheme.outline
                                    Accessible.name: qsTr("Extracted source color %1").arg(modelData.color.rgb)
                                }
                            }
                        }
                        ShellButton { objectName: "colorsAnalyzeButton"; text: qsTr("Analyze source images"); implicitHeight: 44; enabled: root.active && root.runtime.available && !root.runtime.previewBusy && root.draftIssue.length === 0; onClicked: root.refreshPreview(true) }
                    }
                    GridLayout {
                        visible: root.draft.source === "custom"
                        Layout.fillWidth: true
                        columns: width >= 520 ? 2 : 1
                        columnSpacing: 8
                        rowSpacing: 8
                        Repeater {
                            model: ["light", "dark"]
                            delegate: ShellButton {
                                required property string modelData
                                Layout.fillWidth: true
                                implicitHeight: 48
                                enabled: root.controlsEnabled
                                objectName: "colorsSeed_" + modelData
                                text: (modelData === "light" ? qsTr("Light primary") : qsTr("Dark primary")) + " · " + root.draft.custom[modelData]
                                onClicked: root.openColor(modelData, "primary", true)
                            }
                        }
                    }
                    Description { visible: root.draftIssue.length > 0; text: root.draftIssue; color: ShellTheme.warning }
                }
            }
            GridLayout {
                id: previewGrid
                Layout.fillWidth: true
                uniformCellWidths: true
                columns: width >= 520 ? 2 : 1
                columnSpacing: 14
                rowSpacing: 14
                ModePreview { mode: "light" }
                ModePreview { mode: "dark" }
            }
            Card {
                contentItem: ColumnLayout {
                    spacing: 12
                    Heading { text: qsTr("Color roles") }
                    Description { text: qsTr("Generated colors follow the source. Overrides stay exact until you choose Use generated. Transparent roles retain their opacity.") }
                    RowLayout {
                        Layout.fillWidth: true
                        ShellComboBox {
                            objectName: "colorsModeCombo"
                            Layout.fillWidth: true
                            implicitHeight: 44
                            model: [qsTr("Light palette"), qsTr("Dark palette")]
                            currentIndex: root.editorMode === "light" ? 0 : 1
                            Accessible.name: qsTr("Palette to edit")
                            onActivated: index => root.editorMode = index === 0 ? "light" : "dark"
                        }
                        ShellButton { objectName: "colorsResetModeButton"; text: qsTr("Clear overrides"); implicitHeight: 44; enabled: root.controlsEnabled && Object.keys(root.selectedOverrides).length > 0; onClicked: root.resetMode() }
                    }
                    Description {
                        visible: (root.resolution.warnings || []).length > 0
                        color: ShellTheme.warning
                        text: qsTr("Some color combinations have low contrast: %1. Your exact overrides are preserved.").arg(root.contrastLabels.join(", "))
                    }
                }
            }
            Repeater {
                model: [{id: "accents", title: qsTr("Accents")}, {id: "surfaces", title: qsTr("Surfaces")}, {id: "text", title: qsTr("Text and outlines")}, {id: "status", title: qsTr("Status colors")}]
                delegate: Card {
                    id: groupCard
                    required property var modelData
                    contentItem: ColumnLayout {
                        spacing: 10
                        Heading { text: groupCard.modelData.title }
                        Repeater {
                            model: ColorPalette.roles.filter(value => value.group === groupCard.modelData.id)
                            delegate: RowLayout {
                                id: roleRow
                                required property var modelData
                                readonly property bool overridden: Object.prototype.hasOwnProperty.call(root.selectedOverrides, modelData.id)
                                Layout.fillWidth: true
                                spacing: 9
                                ShellButton {
                                    objectName: "colorsRole_" + roleRow.modelData.id
                                    implicitWidth: 48
                                    implicitHeight: 48
                                    enabled: root.controlsEnabled
                                    Accessible.name: qsTr("Edit %1 in the %2 palette").arg(roleRow.modelData.label).arg(root.editorMode)
                                    contentItem: Rectangle { radius: ControlMetrics.fieldRadius; color: root.valueFor(root.editorMode, roleRow.modelData.id); border.color: ShellTheme.outlineStrong; border.width: 1 }
                                    onClicked: root.openColor(root.editorMode, roleRow.modelData.id, false)
                                }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    Layout.minimumWidth: 0
                                    spacing: 2
                                    Label { Layout.fillWidth: true; text: roleRow.modelData.label; color: ShellTheme.onSurface; wrapMode: Text.Wrap; font.pixelSize: 13 }
                                    Description { text: roleRow.overridden ? qsTr("Overridden") : qsTr("Generated"); font.pixelSize: 11 }
                                }
                                ShellButton {
                                    objectName: "colorsGenerated_" + roleRow.modelData.id
                                    text: qsTr("Use generated")
                                    implicitHeight: 44
                                    enabled: root.controlsEnabled && roleRow.overridden
                                    onClicked: root.clearOverride(roleRow.modelData.id)
                                }
                            }
                        }
                    }
                }
            }
            Card {
                contentItem: ColumnLayout {
                    spacing: 12
                    Description {
                        text: !root.runtime.available ? qsTr("The color service is unavailable; the shell keeps its last usable colors. Local editing and saving still work.") : root.runtime.errorMessage || (root.runtime.status === "ready" ? qsTr("Saved palette ready") : qsTr("Saved palette status: %1").arg(root.runtime.status))
                    }
                    ShellButton { objectName: "colorsRetrySavedButton"; text: qsTr("Retry saved source"); implicitHeight: 44; visible: root.runtime.available && root.runtime.status !== "ready"; enabled: root.active; onClicked: root.runtime.retry() }
                    Flow {
                        Layout.fillWidth: true
                        spacing: 8
                        ShellButton { objectName: "colorsSaveButton"; text: root.saving ? qsTr("Saving…") : qsTr("Save colors"); implicitHeight: 44; enabled: root.saveEnabled; onClicked: root.save() }
                        ShellButton { objectName: "colorsDiscardButton"; text: qsTr("Discard changes"); implicitHeight: 44; enabled: root.configAvailable && !root.configuration.busy && !root.saving && root.draftDirty; onClicked: root.discard() }
                        ShellButton { objectName: "colorsResetButton"; text: qsTr("Reset colors…"); implicitHeight: 44; enabled: root.controlsEnabled && (!root.same(root.trustedSettings, root.defaults()) || root.draftDirty); onClicked: resetDialog.open() }
                    }
                }
            }
            Item { Layout.preferredHeight: 16 }
        }
    }
}
