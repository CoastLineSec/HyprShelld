pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    required property var configuration
    required property var runtime
    required property var library
    property bool active: false
    property int layoutDirection: Application.layoutDirection
    property real contentTopMargin: SettingsMetrics.pageTop
    property bool animationsEnabled: true
    property var draft: ({
            enabled: false,
            default: {
                path: "",
                fit: "cover",
                mode: "static",
                lightPath: "",
                darkPath: ""
            },
            outputs: {},
            folders: [],
            transition: { effect: "crossfade", durationMs: 500, direction: "left" }
        })
    property var trustedSettings: ({
            enabled: false,
            default: {
                path: "",
                fit: "cover",
                mode: "static",
                lightPath: "",
                darkPath: ""
            },
            outputs: {},
            folders: [],
            transition: { effect: "crossfade", durationMs: 500, direction: "left" }
        })
    property string draftRevision: ""
    property string selectedMonitor: ""
    property bool initialized: false
    property bool externalChangeWhileEditing: false
    property bool saving: false
    property var submittedSettings: null
    property string localError: ""
    property string saveNotice: ""
    property var previewRecords: ({})
    property string pickerField: "path"
    property string pickerMonitor: ""
    property string validationPurpose: ""
    property var pendingValidationToken: 0
    property var validationPaths: []
    property int validationIndex: 0
    property string selectedLibraryFolder: ""
    property string libraryTarget: ""
    property int editGeneration: 0
    property string folderPickerContext: ""
    property bool folderPickerForRotation: false
    readonly property string effectiveLibraryTarget: selectedRotating ? "" : selectedPaired ? libraryTarget : "path"
    readonly property bool libraryFolderSelected: selectedLibraryFolder.length > 0 && draft.folders.includes(selectedLibraryFolder)
    readonly property bool librarySelectionEnabled: active && assignmentEditable && libraryFolderSelected && ["path", "lightPath", "darkPath"].includes(effectiveLibraryTarget)
    readonly property bool assignmentsUnchanged: sameAssignmentSettings(draft, trustedSettings)

    readonly property var savedSettings: configuration.wallpaperSettings
    readonly property string savedRevision: configuration.revisionToken
    readonly property bool configAvailable: configuration.available && configuration.wallpaperSupported
    readonly property bool appearanceSupported: configuration.available && configuration.effectiveAppearanceSupported === true
    readonly property bool rotationSupported: configuration.available && configuration.wallpaperRotationSupported === true
    readonly property string effectiveAppearanceMode: appearanceSupported ? configuration.effectiveAppearanceMode : ""
    readonly property bool operationBusy: configuration.busy
    readonly property bool draftDirty: initialized && !sameSettings(draft, trustedSettings)
    readonly property bool validating: validationPurpose.length > 0
    readonly property bool controlsEnabled: configAvailable && !operationBusy && !saving && validationPurpose !== "save" && !externalChangeWhileEditing
    readonly property bool selectedOverride: selectedMonitor.length > 0 && Object.prototype.hasOwnProperty.call(draft.outputs, selectedMonitor)
    readonly property var selectedAssignment: draft.outputs[selectedMonitor] || draft.default
    readonly property bool selectedPaired: selectedAssignment.mode === "appearance"
    readonly property bool selectedRotating: selectedAssignment.mode === "rotation"
    readonly property var modeIds: ["static"].concat(appearanceSupported || selectedPaired ? ["appearance"] : []).concat(rotationSupported || selectedRotating ? ["rotation"] : [])
    readonly property var savedSelectedAssignment: trustedSettings.outputs[selectedMonitor] || trustedSettings.default
    readonly property string selectedRotationKey: selectedMonitor.length > 0 && selectedOverride ? selectedMonitor : ""
    readonly property var selectedRotation: (runtime.available && runtime.revisionToken === savedRevision ? runtime.rotations || [] : []).find(row => row.name === selectedRotationKey) || null
    readonly property string rotationPreviewPath: selectedRotating && selectedRotation && runtime.revisionToken === savedRevision && savedSelectedAssignment.mode === "rotation" && savedSelectedAssignment.rotation.folder === selectedAssignment.rotation.folder ? selectedRotation.path : ""
    readonly property bool rotationActionsEnabled: active && assignmentEditable && selectedRotating && !draftDirty && !validating && runtime.available && runtime.rotationSupported === true && savedRevision === draftRevision && runtime.revisionToken === draftRevision && draft.enabled && selectedRotation !== null && ["ready", "paused"].includes(selectedRotation.status) && !["off", "shell-stopped", "unavailable", "external-owner"].includes(runtime.status) && !runtime.busy
    readonly property bool rotationPauseEnabled: active && assignmentEditable && rotationSupported && selectedRotating && savedRevision === draftRevision && !draftDirty && !validating
    readonly property string selectedPreviewPath: selectedRotating ? rotationPreviewPath : selectedPaired ? effectiveAppearanceMode === "light" ? selectedAssignment.lightPath : effectiveAppearanceMode === "dark" ? selectedAssignment.darkPath : "" : selectedAssignment.path
    readonly property string validatedPreviewPath: previewRecords[selectedPreviewPath] && previewRecords[selectedPreviewPath].valid ? selectedPreviewPath : ""
    readonly property url validatedPreviewSource: previewSource(selectedPreviewPath)
    readonly property string previewError: previewRecords[selectedPreviewPath] ? previewRecords[selectedPreviewPath].error : ""
    readonly property bool assignmentEditable: controlsEnabled && (selectedMonitor.length === 0 || selectedOverride)
    readonly property string builtInLightPath: runtime.builtInLightPath || ""
    readonly property string builtInDarkPath: runtime.builtInDarkPath || ""
    readonly property bool builtInPairAvailable: builtInLightPath.length > 0 && builtInDarkPath.length > 0
    readonly property bool builtInPairEnabled: active && assignmentEditable && appearanceSupported && builtInPairAvailable
    readonly property string draftIssue: {
        if (!transitionValid(draft.transition))
            return qsTr("Choose a supported transition, a duration from 100 to 2000 ms, and a direction.");
        if (draft.folders.length > 16)
            return qsTr("Keep no more than 16 wallpaper folders. Remove a folder before saving.");
        if (Object.keys(draft.outputs).length > 32)
            return qsTr("Keep no more than 32 display overrides. Remove an unused override before saving.");
        if (draft.enabled && !assignmentComplete(draft.default))
            return draft.default.mode === "rotation" ? qsTr("Choose a default rotation folder before enabling wallpaper management.") : draft.default.mode === "appearance" ? qsTr("Choose both default light and dark images before enabling wallpaper management.") : qsTr("Choose a default image before enabling wallpaper management.");
        for (const name of Object.keys(draft.outputs)) {
            if (!assignmentComplete(draft.outputs[name]))
                return draft.outputs[name].mode === "rotation" ? qsTr("Choose a rotation folder for %1, or turn off its override.").arg(name) : draft.outputs[name].mode === "appearance" ? qsTr("Choose both light and dark images for %1, or turn off its override.").arg(name) : qsTr("Choose an image for %1, or turn off its override.").arg(name);
        }
        for (const assignment of [draft.default].concat(Object.values(draft.outputs))) {
            if (!rotationValid(assignment.rotation || rotationDefaults()))
                return qsTr("Choose an absolute rotation folder, an interval from 1 to 1440 minutes, and a daily time in HH:MM format.");
            if (assignment.mode === "rotation" && !rotationSupported)
                return qsTr("Update or reconnect the settings service before saving folder rotation.");
        }
        if (draft.enabled && !assignmentsUnchanged && !appearanceSupported && [draft.default].concat(Object.values(draft.outputs)).some(assignment => assignment.mode === "appearance"))
            return qsTr("Shared appearance is unavailable. Update or reconnect the settings service before enabling paired wallpapers.");
        return "";
    }
    readonly property bool draftValid: draftIssue.length === 0
    readonly property bool saveEnabled: controlsEnabled && draftDirty && draftValid
    readonly property var displayChoices: buildDisplayChoices()
    readonly property int selectedDisplayIndex: {
        for (let index = 0; index < displayChoices.length; ++index) {
            if (displayChoices[index].name === selectedMonitor)
                return index;
        }
        return 0;
    }
    readonly property var selectedDisplay: displayChoices[selectedDisplayIndex] || displayChoices[0]
    readonly property var fitIds: ["cover", "contain", "tile"]
    readonly property string currentRuntimeStatus: runtime.available ? runtime.status : "shell-stopped"
    readonly property bool runtimeWarning: ["partial", "missing-image", "external-owner", "failed", "unavailable"].includes(currentRuntimeStatus)
    readonly property string runtimeTitle: {
        switch (currentRuntimeStatus) {
        case "off":
            return qsTr("Wallpaper management is off");
        case "shell-stopped":
            return qsTr("Shell stopped — preferences can still be saved");
        case "starting":
            return qsTr("Starting hyprpaper…");
        case "ready":
            return qsTr("Wallpaper requests accepted");
        case "applying":
            return qsTr("Applying saved wallpapers…");
        case "partial":
            return qsTr("Some displays need attention");
        case "missing-image":
            return qsTr("A saved image is unavailable");
        case "external-owner":
            return qsTr("Another hyprpaper instance is in control");
        case "unavailable":
            return qsTr("Wallpaper management unavailable");
        default:
            return qsTr("Wallpaper could not be applied");
        }
    }
    readonly property string serviceError: configuration.lastErrorOperation === "wallpaper" || configuration.lastErrorOperation === "wallpaper-reset" ? configuration.lastErrorMessage : ""
    readonly property bool resetEnabled: configAvailable && !operationBusy && !saving && validationPurpose !== "save" && !externalChangeWhileEditing && (draftDirty || !sameSettings(trustedSettings, defaults()))

    objectName: "wallpaperPage"
    padding: 0
    background: Rectangle {
        color: "transparent"
    }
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
    palette.mid: ShellTheme.outline
    palette.dark: ShellTheme.outlineStrong

    component Card: Frame {
        Layout.fillWidth: true
        padding: SettingsMetrics.sectionPadding
        background: SettingsSectionBackground {}
    }

    component AppearanceImageCard: Frame {
        id: imageCard
        required property string appearance
        readonly property string pathField: appearance === "light" ? "lightPath" : "darkPath"
        readonly property string selectedPath: root.selectedAssignment[pathField]
        readonly property var preview: root.previewRecords[selectedPath]
        readonly property bool currentAppearance: root.effectiveAppearanceMode === appearance
        objectName: "wallpaper" + (appearance === "light" ? "Light" : "Dark") + "Card"
        Layout.fillWidth: true
        padding: 16
        background: Rectangle {
            radius: 12
            color: ShellTheme.floating
            border.color: imageCard.currentAppearance ? ShellTheme.primary : ShellTheme.outline
        }
        contentItem: ColumnLayout {
            spacing: 10
            Label {
                Layout.fillWidth: true
                text: imageCard.appearance === "light" ? qsTr("Light image") : qsTr("Dark image")
                font.pixelSize: 16
                font.weight: Font.DemiBold
                color: ShellTheme.onSurface
            }
            Label {
                Layout.fillWidth: true
                text: imageCard.currentAppearance ? qsTr("Current shared appearance") : imageCard.appearance === "light" ? qsTr("Used when appearance is light") : qsTr("Used when appearance is dark")
                color: imageCard.currentAppearance ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                font.pixelSize: 11
                wrapMode: Text.Wrap
            }
            WallpaperPreview {
                objectName: "wallpaper" + (imageCard.appearance === "light" ? "Light" : "Dark") + "Preview"
                Layout.fillWidth: true
                Layout.preferredHeight: 150
                imageSource: root.previewSource(imageCard.selectedPath)
                imageSize: root.previewSize(imageCard.selectedPath)
                fit: root.selectedAssignment.fit
                displayName: imageCard.appearance === "light" ? qsTr("Light image") : qsTr("Dark image")
                displayWidth: root.selectedDisplay.width || 1920
                displayHeight: root.selectedDisplay.height || 1080
                checking: root.validationPurpose === "preview" && !imageCard.preview && imageCard.selectedPath.length > 0
            }
            Label {
                objectName: "wallpaper" + (imageCard.appearance === "light" ? "Light" : "Dark") + "Path"
                Layout.fillWidth: true
                text: imageCard.selectedPath || qsTr("No image selected")
                color: ShellTheme.onSurface
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                font.pixelSize: 12
            }
            Label {
                Layout.fillWidth: true
                visible: !!imageCard.preview && imageCard.preview.error.length > 0
                text: imageCard.preview ? imageCard.preview.error : ""
                color: ShellTheme.warning
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.pixelSize: 12
            }
            ShellButton {
                objectName: "wallpaperChoose" + (imageCard.appearance === "light" ? "Light" : "Dark") + "Button"
                text: imageCard.appearance === "light" ? qsTr("Choose light image…") : qsTr("Choose dark image…")
                implicitHeight: 44
                Layout.fillWidth: true
                enabled: root.assignmentEditable
                onClicked: root.chooseImage(imageCard.pathField)
            }
        }
    }

    function defaults() {
        return normalized({
            enabled: false,
            default: {
                path: "",
                fit: "cover",
                mode: "static",
                lightPath: "",
                darkPath: ""
            },
            outputs: {},
            folders: [],
            transition: transitionDefaults()
        });
    }
    function copy(value) {
        return JSON.parse(JSON.stringify(value));
    }
    function normalized(value) {
        const result = copy(value);
        result.folders = result.folders || [];
        result.transition = result.transition || transitionDefaults();
        for (const assignment of [result.default].concat(Object.values(result.outputs))) {
            assignment.mode = assignment.mode || "static";
            assignment.lightPath = assignment.lightPath || "";
            assignment.darkPath = assignment.darkPath || "";
            assignment.rotation = assignment.rotation || rotationDefaults();
        }
        return result;
    }
    function activePaths(assignment) {
        if (assignment.mode === "rotation")
            return [];
        return assignment.mode === "appearance" ? [assignment.lightPath, assignment.darkPath] : [assignment.path];
    }
    function assignmentComplete(assignment) {
        if (assignment.mode === "rotation")
            return assignment.rotation.folder.length > 0;
        return activePaths(assignment).every(path => path.length > 0);
    }
    function sameAssignment(left, right) {
        return left.path === right.path && left.fit === right.fit && (left.mode || "static") === (right.mode || "static") && (left.lightPath || "") === (right.lightPath || "") && (left.darkPath || "") === (right.darkPath || "") && sameRotation(left.rotation, right.rotation);
    }
    function rotationDefaults() {
        return { folder: "", schedule: "interval", intervalMinutes: 5, dailyTime: "09:00", paused: false };
    }
    function sameRotation(left, right) {
        left = left || rotationDefaults();
        right = right || rotationDefaults();
        return left.folder === right.folder && left.schedule === right.schedule && left.intervalMinutes === right.intervalMinutes && left.dailyTime === right.dailyTime && left.paused === right.paused;
    }
    function sameNonRotationAssignments(left, right) {
        const first = normalized(left);
        const second = normalized(right);
        for (const settings of [first, second]) {
            for (const assignment of [settings.default].concat(Object.values(settings.outputs)))
                assignment.rotation = rotationDefaults();
        }
        return sameAssignmentSettings(first, second);
    }
    function rotationValid(value) {
        return value && typeof value.folder === "string" && (value.folder === "" || (value.folder.startsWith("/") && !/[\u0000-\u001f\u007f]/.test(value.folder) && !value.folder.split("/").some(part => part === "." || part === "..") && !value.folder.includes("//") && (value.folder === "/" || !value.folder.endsWith("/")))) && ["interval", "daily"].includes(value.schedule) && Number.isInteger(value.intervalMinutes) && value.intervalMinutes >= 1 && value.intervalMinutes <= 1440 && /^(?:[01][0-9]|2[0-3]):[0-5][0-9]$/.test(value.dailyTime) && typeof value.paused === "boolean";
    }
    function setRotation(field, value) {
        if (!assignmentEditable || !rotationSupported || !["folder", "schedule", "intervalMinutes", "dailyTime", "paused"].includes(field))
            return;
        const changed = copy(draft);
        const assignment = selectedMonitor.length > 0 ? changed.outputs[selectedMonitor] : changed.default;
        assignment.rotation[field] = value;
        edit(changed);
    }
    function pauseRotation() {
        if (!rotationPauseEnabled)
            return;
        setRotation("paused", !selectedAssignment.rotation.paused);
        save();
    }
    function stepRotation(direction) {
        if (rotationActionsEnabled && (direction === -1 || direction === 1))
            runtime.stepRotation(selectedRotationKey, direction, draftRevision);
    }
    function sameSettings(left, right) {
        return sameAssignmentSettings(left, right) && JSON.stringify(left.folders || []) === JSON.stringify(right.folders || []) && sameTransition(left.transition, right.transition);
    }
    function transitionDefaults() {
        return { effect: "crossfade", durationMs: 500, direction: "left" };
    }
    function sameTransition(left, right) {
        left = left || transitionDefaults();
        right = right || transitionDefaults();
        return left.effect === right.effect && left.durationMs === right.durationMs && left.direction === right.direction;
    }
    function transitionValid(value) {
        return value && ["none", "crossfade", "slide", "wipe", "zoom", "circle"].includes(value.effect) && Number.isInteger(value.durationMs) && value.durationMs >= 100 && value.durationMs <= 2000 && ["left", "right", "up", "down"].includes(value.direction);
    }
    function setTransition(field, value) {
        if (!controlsEnabled || !["effect", "durationMs", "direction"].includes(field))
            return;
        const changed = copy(draft);
        changed.transition[field] = value;
        if (transitionValid(changed.transition))
            edit(changed);
    }
    function resetTransition() {
        const changed = copy(draft);
        changed.transition = transitionDefaults();
        edit(changed);
    }
    function sameAssignmentSettings(left, right) {
        if (!left || !right || left.enabled !== right.enabled || !sameAssignment(left.default, right.default))
            return false;
        const names = Object.keys(left.outputs).sort();
        if (JSON.stringify(names) !== JSON.stringify(Object.keys(right.outputs).sort()))
            return false;
        for (const name of names) {
            if (!sameAssignment(left.outputs[name], right.outputs[name]))
                return false;
        }
        return true;
    }
    function buildDisplayChoices() {
        const screens = Array.from(Application.screens);
        const current = screens.find(screen => screen.name && screen.name === root.Screen.name);
        const choices = [
            {
                name: "",
                label: qsTr("All displays · default"),
                width: current?.width || 1920,
                height: current?.height || 1080,
                connected: true
            }
        ];
        const names = [];
        for (const display of runtime ? runtime.displays : []) {
            if (!display.name || names.includes(display.name))
                continue;
            names.push(display.name);
            const screen = screens.find(item => item.name === display.name);
            choices.push({
                name: display.name,
                label: display.name,
                description: display.description || "",
                width: screen?.width || display.width,
                height: screen?.height || display.height,
                connected: true
            });
        }
        for (const name of Object.keys(draft.outputs).sort()) {
            if (!names.includes(name))
                choices.push({
                    name: name,
                    label: qsTr("%1 · not connected").arg(name),
                    width: 1920,
                    height: 1080,
                    connected: false
                });
        }
        return choices;
    }
    function cancelValidation() {
        pendingValidationToken = 0;
        validationPurpose = "";
        validationPaths = [];
        validationIndex = 0;
    }
    function loadCurrent() {
        if (!configAvailable || !savedSettings)
            return;
        const missingPreview = active && validationPurpose !== "preview" && activePaths(selectedAssignment).some(path => path.length > 0 && !previewRecords[path]);
        const refreshImagePreview = !initialized || !sameAssignmentSettings(savedSettings, draft) || missingPreview;
        if (refreshImagePreview || validationPurpose !== "preview")
            cancelValidation();
        ++editGeneration;
        libraryTarget = "";
        trustedSettings = normalized(savedSettings);
        draft = normalized(savedSettings);
        reconcileLibraryFolder();
        draftRevision = savedRevision;
        initialized = true;
        externalChangeWhileEditing = false;
        saving = false;
        submittedSettings = null;
        localError = "";
        if (!displayChoices.some(choice => choice.name === selectedMonitor))
            selectedMonitor = "";
        if (refreshImagePreview)
            requestPreview();
    }
    function observeAuthority() {
        if (!configAvailable || !savedSettings)
            return;
        if (saving && submittedSettings && sameSettings(savedSettings, submittedSettings)) {
            loadCurrent();
            saveNotice = qsTr("Preferences saved. Runtime status below is reported separately.");
        } else if (!initialized || (!draftDirty && !saving)) {
            loadCurrent();
        } else if (savedRevision !== draftRevision) {
            cancelValidation();
            saving = false;
            externalChangeWhileEditing = true;
            saveNotice = "";
        }
    }
    function edit(changed) {
        if (!controlsEnabled)
            return;
        const changedAssignments = !sameAssignmentSettings(changed, draft);
        if (changedAssignments)
            cancelValidation();
        ++editGeneration;
        draft = normalized(changed);
        reconcileLibraryFolder();
        localError = "";
        saveNotice = "";
        if (changedAssignments)
            requestPreview();
    }
    function setManagement(value) {
        const changed = copy(draft);
        changed.enabled = value;
        edit(changed);
    }
    function selectMonitor(name) {
        libraryTarget = "";
        selectedMonitor = name;
        requestPreview();
    }
    function setOverride(value) {
        if (!controlsEnabled || selectedMonitor.length === 0)
            return;
        const changed = copy(draft);
        libraryTarget = "";
        if (value)
            changed.outputs[selectedMonitor] = copy(draft.default);
        else
            delete changed.outputs[selectedMonitor];
        edit(changed);
        if (!value && !displayChoices.some(choice => choice.name === selectedMonitor))
            selectMonitor("");
    }
    function choosePath(path, field = "path") {
        if (!assignmentEditable || path.length === 0 || !["path", "lightPath", "darkPath"].includes(field))
            return;
        const changed = copy(draft);
        const assignment = selectedMonitor.length > 0 ? changed.outputs[selectedMonitor] : changed.default;
        assignment[field] = path;
        edit(changed);
    }
    function chooseImage(field) {
        if (!assignmentEditable || !["path", "lightPath", "darkPath"].includes(field))
            return;
        pickerField = field;
        pickerMonitor = selectedMonitor;
        imageDialog.open();
    }
    function useBuiltInPair() {
        if (!builtInPairEnabled)
            return;
        const changed = copy(draft);
        const assignment = selectedMonitor.length > 0 ? changed.outputs[selectedMonitor] : changed.default;
        assignment.mode = "appearance";
        assignment.lightPath = builtInLightPath;
        assignment.darkPath = builtInDarkPath;
        libraryTarget = "";
        edit(changed);
    }
    function setMode(index) {
        if (!assignmentEditable || ![0, 1, 2].includes(index) || (index === 1 && !appearanceSupported) || (index === 2 && !rotationSupported))
            return;
        const changed = copy(draft);
        libraryTarget = "";
        const assignment = selectedMonitor.length > 0 ? changed.outputs[selectedMonitor] : changed.default;
        assignment.mode = ["static", "appearance", "rotation"][index];
        edit(changed);
    }
    function setFit(index) {
        if (!assignmentEditable || index < 0 || index >= fitIds.length)
            return;
        const changed = copy(draft);
        const assignment = selectedMonitor.length > 0 ? changed.outputs[selectedMonitor] : changed.default;
        assignment.fit = fitIds[index];
        edit(changed);
    }
    function requestPreview() {
        if (validationPurpose === "save")
            return;
        cancelValidation();
        previewRecords = {};
        if (!runtime || !active || !initialized)
            return;
        validationPaths = activePaths(selectedAssignment).concat([rotationPreviewPath, builtInLightPath, builtInDarkPath]).filter((path, index, paths) => path.length > 0 && paths.indexOf(path) === index);
        if (validationPaths.length === 0)
            return;
        validationPurpose = "preview";
        validateNextPreview();
    }
    function previewSource(path) {
        return previewRecords[path] ? previewRecords[path].source : "";
    }
    function previewSize(path) {
        const record = previewRecords[path];
        return Qt.size(record?.width ?? 0, record?.height ?? 0);
    }
    function validateNextPreview() {
        if (validationIndex >= validationPaths.length) {
            cancelValidation();
            return;
        }
        const path = validationPaths[validationIndex];
        pendingValidationToken = runtime.validateImage(path);
        if (!pendingValidationToken) {
            finishPreview(path, false, qsTr("The image could not be checked. Choose it again to retry."));
        }
    }
    function finishPreview(path, valid, message) {
        const records = copy(previewRecords);
        const size = valid && runtime.previewImageSize ? runtime.previewImageSize(path) : null;
        records[path] = {
            valid: valid,
            width: size?.width ?? 0,
            height: size?.height ?? 0,
            source: valid ? runtime.previewUrl(path).toString() : "",
            error: valid ? "" : message
        };
        previewRecords = records;
        ++validationIndex;
        validateNextPreview();
    }
    function save() {
        if (!saveEnabled)
            return;
        if (savedRevision !== draftRevision) {
            observeAuthority();
            return;
        }
        if (assignmentsUnchanged || sameNonRotationAssignments(draft, trustedSettings)) {
            localError = "";
            saveNotice = "";
            saving = true;
            submittedSettings = copy(draft);
            configuration.setWallpaper(copy(draft), draftRevision);
            Qt.callLater(settleSave);
            return;
        }
        cancelValidation();
        localError = "";
        saveNotice = "";
        const paths = [];
        function include(assignment, previous) {
            const currentPaths = root.activePaths(assignment);
            const previousPaths = previous ? root.activePaths(previous) : [];
            const activeChanged = !previous || assignment.mode !== previous.mode || JSON.stringify(currentPaths) !== JSON.stringify(previousPaths);
            if (root.draft.enabled || activeChanged) {
                for (const path of currentPaths) {
                    if (path.length > 0 && !paths.includes(path))
                        paths.push(path);
                }
            }
        }
        include(draft.default, trustedSettings.default);
        for (const name of Object.keys(draft.outputs).sort())
            include(draft.outputs[name], trustedSettings.outputs[name]);
        validationPaths = paths;
        validationIndex = 0;
        validationPurpose = "save";
        validateNext();
    }
    function validateNext() {
        if (!configAvailable || externalChangeWhileEditing || savedRevision !== draftRevision) {
            cancelValidation();
            observeAuthority();
            return;
        }
        if (!draftValid) {
            cancelValidation();
            localError = draftIssue;
            return;
        }
        if (validationIndex >= validationPaths.length) {
            cancelValidation();
            saving = true;
            submittedSettings = copy(draft);
            configuration.setWallpaper(copy(draft), draftRevision);
            Qt.callLater(settleSave);
            return;
        }
        pendingValidationToken = runtime.validateImage(validationPaths[validationIndex]);
        if (!pendingValidationToken) {
            cancelValidation();
            localError = qsTr("The image could not be checked. Nothing was saved; try again.");
        }
    }
    function validationCompleted(token, path, valid, message) {
        if (!pendingValidationToken || token !== pendingValidationToken)
            return;
        pendingValidationToken = 0;
        if (validationPurpose === "preview") {
            if (path !== validationPaths[validationIndex])
                return;
            finishPreview(path, valid, message);
        } else if (validationPurpose === "save") {
            if (path !== validationPaths[validationIndex])
                return;
            if (!valid) {
                cancelValidation();
                localError = message || qsTr("The image is unavailable or unsupported. Nothing was saved.");
                return;
            }
            ++validationIndex;
            validateNext();
        }
    }
    function settleSave() {
        if (!saving || operationBusy)
            return;
        observeAuthority();
        if (saving) {
            saving = false;
            submittedSettings = null;
            localError = serviceError || qsTr("The wallpaper preferences were not confirmed saved. Your draft is retained.");
        }
    }
    function revealAlert() {
        Qt.callLater(() => {
            if (root.externalChangeWhileEditing || root.localError.length > 0)
                scroll.contentItem.contentY = 0;
        });
    }
    function reset() {
        if (!resetEnabled)
            return;
        cancelValidation();
        saving = true;
        submittedSettings = defaults();
        localError = "";
        configuration.resetWallpaper(draftRevision);
        Qt.callLater(settleSave);
    }
    function reconcileLibraryFolder() {
        if (!draft.folders.includes(selectedLibraryFolder))
            selectedLibraryFolder = draft.folders.length > 0 ? draft.folders[0] : "";
    }
    function selectLibraryFolder(path) {
        if (controlsEnabled && draft.folders.includes(path))
            selectedLibraryFolder = path;
    }
    function chooseLibraryTarget(field) {
        if (assignmentEditable && selectedPaired && ["lightPath", "darkPath"].includes(field))
            libraryTarget = field;
    }
    function libraryContext() {
        return JSON.stringify([selectedLibraryFolder, selectedMonitor, selectedAssignment.mode, effectiveLibraryTarget, editGeneration, library.generationToken, library.page, configAvailable, active, controlsEnabled]);
    }
    function chooseLibraryImage(path, context) {
        if (!librarySelectionEnabled || context !== libraryContext() || library.folder !== selectedLibraryFolder || !library.active)
            return;
        if (!library.entries.some(entry => entry.path === path && entry.status === "ready"))
            return;
        choosePath(path, effectiveLibraryTarget);
    }
    function folderContext() {
        return JSON.stringify([editGeneration, savedRevision, configAvailable, active, externalChangeWhileEditing, folderPickerForRotation ? selectedMonitor : ""]);
    }
    function chooseFolder(forRotation = false) {
        if (!controlsEnabled || !active || draft.folders.length >= 16 || (forRotation && (!assignmentEditable || !rotationSupported)))
            return;
        folderPickerForRotation = forRotation;
        folderPickerContext = folderContext();
        folderDialog.open();
    }
    function acceptFolder(url, context) {
        if (!controlsEnabled || !active || context !== folderContext())
            return;
        const path = library.localFolderPath(url);
        if (!path) {
            localError = qsTr("Choose a local folder with a supported absolute path.");
            return;
        }
        if (draft.folders.includes(path)) {
            selectedLibraryFolder = path;
            if (folderPickerForRotation)
                setRotation("folder", path);
            return;
        }
        if (draft.folders.length >= 16) {
            localError = qsTr("Keep no more than 16 wallpaper folders. Remove one before adding another.");
            return;
        }
        const changed = copy(draft);
        changed.folders.push(path);
        edit(changed);
        selectedLibraryFolder = path;
        if (folderPickerForRotation)
            setRotation("folder", path);
    }
    function removeLibraryFolder() {
        if (!controlsEnabled || !libraryFolderSelected)
            return;
        const changed = copy(draft);
        changed.folders = changed.folders.filter(path => path !== selectedLibraryFolder);
        edit(changed);
    }

    Binding {
        target: root.library
        property: "folder"
        value: root.libraryFolderSelected ? root.selectedLibraryFolder : ""
    }
    Binding {
        target: root.library
        property: "active"
        value: root.active && root.configAvailable && root.libraryFolderSelected
    }

    onSavedSettingsChanged: Qt.callLater(observeAuthority)
    onSavedRevisionChanged: Qt.callLater(observeAuthority)
    onRotationPreviewPathChanged: if (active && initialized && validationPurpose !== "save")
        requestPreview()
    onExternalChangeWhileEditingChanged: if (externalChangeWhileEditing) {
        ++editGeneration;
        revealAlert();
    }
    onLocalErrorChanged: if (localError.length > 0)
        revealAlert()
    onConfigAvailableChanged: {
        if (!configAvailable) {
            ++editGeneration;
            cancelValidation();
        } else
            Qt.callLater(observeAuthority);
    }
    onDraftValidChanged: {
        if (!draftValid && validationPurpose === "save") {
            cancelValidation();
            localError = draftIssue;
        }
    }
    onOperationBusyChanged: if (!operationBusy)
        Qt.callLater(settleSave)
    onActiveChanged: {
        if (!active)
            ++editGeneration;
        if (active && initialized && runtime) {
            runtime.refreshDisplays();
            requestPreview();
        } else if (validationPurpose === "preview") {
            cancelValidation();
        }
    }
    Component.onCompleted: {
        observeAuthority();
        if (active)
            runtime.refreshDisplays();
    }

    Connections {
        target: root.runtime
        function onValidationFinished(token, path, valid, message) {
            root.validationCompleted(token, path, valid, message);
        }
    }

    FileDialog {
        id: imageDialog
        objectName: "wallpaperFileDialog"
        title: qsTr("Choose a wallpaper")
        fileMode: FileDialog.OpenFile
        nameFilters: [qsTr("PNG and JPEG images (*.png *.jpg *.jpeg *.PNG *.JPG *.JPEG)")]
        onAccepted: {
            const path = root.runtime.localFilePath(selectedFile);
            if (root.pickerMonitor !== root.selectedMonitor)
                return;
            if (path.length > 0)
                root.choosePath(path, root.pickerField);
            else
                root.localError = qsTr("Choose a local PNG or JPEG image.");
        }
    }

    FolderDialog {
        id: folderDialog
        objectName: "wallpaperFolderDialog"
        title: qsTr("Add a wallpaper folder")
        options: FolderDialog.ReadOnly
        onAccepted: root.acceptFolder(selectedFolder, root.folderPickerContext)
    }

    SettingsDialog {
        id: resetDialog
        objectName: "wallpaperResetDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(430, root.width - 16)
        implicitHeight: 270
        height: Math.min(implicitHeight, parent ? parent.height - 24 : implicitHeight)
        modal: true
        title: qsTr("Reset wallpaper preferences?")
        palette: root.palette
        closePolicy: Popup.CloseOnEscape
        onOpened: resetCancelButton.forceActiveFocus()
        contentItem: SettingsScrollView {
            contentWidth: availableWidth
            clip: true
            Label {
                width: parent.width
                text: qsTr("Turn off HyprShelld wallpaper management, clear all image assignments and folders, and restore rotation and transition defaults. Original folders, image files, and personal hyprpaper configuration are not changed.")
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }
        }
        footer: SettingsDialog.Actions {
            ShellButton {
                id: resetCancelButton
                text: qsTr("Cancel")
                implicitHeight: 44
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: resetDialog.reject()
            }
            ShellButton {
                objectName: "wallpaperConfirmResetButton"
                text: qsTr("Reset wallpapers")
                implicitHeight: 44
                enabled: root.resetEnabled
                DialogButtonBox.buttonRole: DialogButtonBox.ResetRole
                onClicked: {
                    root.reset();
                    resetDialog.close();
                }
            }
        }
    }

    SettingsScrollView {
        id: scroll
        objectName: "wallpaperScrollView"
        // Leave space for both wallpaper targets at the minimum pane width.
        readonly property int pageInset: root.width < 560 ? Math.min(24, SettingsMetrics.pageInset)
            : SettingsMetrics.pageInset
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: SettingsMetrics.sectionGap

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: scroll.pageInset
                Layout.rightMargin: scroll.pageInset
                Layout.topMargin: root.contentTopMargin
                spacing: 6
                Label {
                    text: qsTr("Wallpaper")
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                    Accessible.role: Accessible.Heading
                    color: ShellTheme.onBackground
                }
                Label {
                    Layout.fillWidth: true
                    text: qsTr("A view for every display, rendered by hyprpaper.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                Layout.leftMargin: scroll.pageInset
                Layout.rightMargin: scroll.pageInset
                spacing: SettingsMetrics.sectionGap

                Card {
                    visible: !root.configAvailable || root.externalChangeWhileEditing || root.localError.length > 0 || root.serviceError.length > 0
                    contentItem: ColumnLayout {
                        spacing: 10
                        Label {
                            objectName: "wallpaperDraftAlert"
                            Layout.fillWidth: true
                            text: !root.configuration.wallpaperSupported && root.configuration.available ? qsTr("The running settings service does not support wallpaper preferences. Update the HyprShelld services before saving.") : !root.configAvailable ? qsTr("The settings service is unavailable. Your draft is kept here; saving is disabled.") : root.externalChangeWhileEditing ? qsTr("Settings changed elsewhere. Your wallpaper draft is preserved. Load current settings before editing or saving again.") : root.localError || root.serviceError
                            color: ShellTheme.error
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            Accessible.role: Accessible.AlertMessage
                        }
                        ShellButton {
                            objectName: "wallpaperLoadCurrentButton"
                            visible: root.externalChangeWhileEditing
                            enabled: root.configAvailable && !root.operationBusy
                            text: qsTr("Load current settings")
                            implicitHeight: 44
                            onClicked: root.loadCurrent()
                        }
                    }
                }

                WallpaperPreview {
                    Layout.fillWidth: true
                    visible: !root.selectedPaired
                    Layout.preferredHeight: root.width < 560 ? 190 : 265
                    imageSource: root.validatedPreviewSource
                    imageSize: root.previewSize(root.selectedPreviewPath)
                    fit: root.selectedAssignment.fit
                    checking: root.validationPurpose === "preview"
                    displayName: root.selectedDisplay.label
                    displayWidth: root.selectedDisplay.width || 1920
                    displayHeight: root.selectedDisplay.height || 1080
                }
                Label {
                    Layout.fillWidth: true
                    visible: !root.selectedPaired
                    text: root.previewError || (root.selectedRotating ? qsTr("Reported rotation image · The saved schedule and Previous/Next can change your desktop. Draft edits take effect only after saving.") : root.selectedAssignment.fit === "tile" ? qsTr("Draft preview · Tile repeats the image at its original size.") : qsTr("Draft preview · Your desktop changes only after saving."))
                    color: root.previewError ? ShellTheme.warning : ShellTheme.onSurfaceMuted
                    font.pixelSize: 12
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }

                Card {
                    contentItem: ColumnLayout {
                        spacing: 16
                        SettingsToggleRow {
                            Layout.fillWidth: true
                            title: qsTr("Manage wallpapers with HyprShelld")
                            description: qsTr("Opt in to the shell's hyprpaper service. Turning this off keeps your saved image choices.")
                            checked: root.draft.enabled
                            enabled: root.controlsEnabled
                            controlObjectName: "wallpaperEnabledSwitch"
                            onValueModified: value => root.setManagement(value)
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("If another desktop manages your wallpaper, turn off its wallpaper feature before enabling this one. HyprShelld does not remove or reconfigure other desktop services.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                    }
                }

                Card {
                    contentItem: ColumnLayout {
                        spacing: 14
                        Label {
                            text: qsTr("Display & image")
                            color: ShellTheme.onSurface
                            font.pixelSize: 17
                            font.weight: Font.DemiBold
                        }
                        ShellComboBox {
                            objectName: "wallpaperDisplaySelector"
                            Layout.fillWidth: true
                            implicitHeight: 44
                            model: root.displayChoices
                            textRole: "label"
                            currentIndex: root.selectedDisplayIndex
                            enabled: root.validationPurpose !== "save" && !root.saving
                            Accessible.name: qsTr("Wallpaper display")
                            onActivated: index => root.selectMonitor(root.displayChoices[index].name)
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.selectedMonitor.length === 0 ? qsTr("Used by every display without its own override, including newly connected displays.") : root.selectedDisplay.connected ? root.selectedDisplay.description || qsTr("Connected display") : qsTr("This saved connector is not currently connected. Its assignment is retained and is not moved to another display.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                            font.pixelSize: 12
                        }
                        SettingsToggleRow {
                            Layout.fillWidth: true
                            visible: root.selectedMonitor.length > 0
                            title: qsTr("Use different wallpapers on this display")
                            description: root.selectedOverride ? qsTr("Turn off to inherit the default images, mode, and fit.") : qsTr("This display inherits the default images, mode, and fit.")
                            checked: root.selectedOverride
                            enabled: root.controlsEnabled
                            controlObjectName: "wallpaperOverrideSwitch"
                            onValueModified: value => root.setOverride(value)
                        }
                        SettingsSelectRow {
                            Layout.fillWidth: true
                            title: qsTr("Wallpaper mode")
                            description: qsTr("Keep one image, follow light/dark appearance, or rotate a folder of images.")
                            model: root.modeIds.map(mode => mode === "rotation" ? qsTr("Folder rotation") : mode === "appearance" ? qsTr("Follow appearance") : qsTr("Single image"))
                            controlWidth: root.width < 560 ? 168 : 190
                            currentIndex: root.modeIds.indexOf(root.selectedAssignment.mode)
                            enabled: root.assignmentEditable
                            controlObjectName: "wallpaperModeSelector"
                            onValueModified: index => root.setMode(["static", "appearance", "rotation"].indexOf(root.modeIds[index]))
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !root.appearanceSupported
                            text: qsTr("Shared appearance is unavailable. Paired wallpapers require an updated, connected settings service.")
                            color: ShellTheme.warning
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        Label {
                            objectName: "wallpaperAppearanceExplanation"
                            Layout.fillWidth: true
                            visible: root.selectedPaired
                            text: qsTr("Both images follow the Appearance page's manual, system, or scheduled mode. Choosing or previewing an image does not change the shell theme, its schedule, or Night Light.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        GridLayout {
                            objectName: "wallpaperAppearanceGrid"
                            Layout.fillWidth: true
                            visible: root.selectedPaired
                            columns: root.width >= 680 ? 2 : 1
                            columnSpacing: 12
                            rowSpacing: 12
                            AppearanceImageCard {
                                appearance: "light"
                            }
                            AppearanceImageCard {
                                appearance: "dark"
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: root.selectedPaired
                            text: root.selectedAssignment.fit === "tile" ? qsTr("Draft previews · Tile pattern is illustrative; actual tile size follows the image pixels.") : qsTr("Draft previews · Your desktop changes only after saving.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !root.selectedPaired && !root.selectedRotating
                            text: root.selectedAssignment.path || qsTr("No image selected")
                            font.weight: Font.Medium
                            color: ShellTheme.onSurface
                            wrapMode: Text.WrapAnywhere
                            textFormat: Text.PlainText
                            objectName: "wallpaperSelectedPath"
                        }
                        ShellButton {
                            objectName: "wallpaperChooseImageButton"
                            visible: !root.selectedPaired && !root.selectedRotating
                            text: qsTr("Choose image…")
                            implicitHeight: 44
                            enabled: root.assignmentEditable
                            onClicked: root.chooseImage("path")
                        }
                        SettingsSelectRow {
                            Layout.fillWidth: true
                            title: qsTr("Image fit")
                            description: (root.selectedPaired ? qsTr("Shared by both images. ") : "") + (root.selectedAssignment.fit === "contain" ? qsTr("Show the whole image with black space around it when needed.") : root.selectedAssignment.fit === "tile" ? qsTr("Repeat the image without stretching it.") : qsTr("Fill the display and crop the edges when needed."))
                            model: [qsTr("Cover"), qsTr("Contain"), qsTr("Tile")]
                            controlWidth: root.width < 560 ? 116 : 155
                            currentIndex: root.fitIds.indexOf(root.selectedAssignment.fit)
                            enabled: root.assignmentEditable
                            controlObjectName: "wallpaperFitSelector"
                            onValueModified: index => root.setFit(index)
                        }
                        Label {
                            Layout.fillWidth: true
                            text: qsTr("PNG or JPEG, up to 32 MiB and 32 megapixels. Images stay in their original location; moving or deleting a file can make its wallpaper unavailable.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: !root.draftValid
                            text: root.draftIssue
                            color: ShellTheme.warning
                            wrapMode: Text.Wrap
                        }
                    }
                }

                WallpaperRotationCard {
                    Layout.fillWidth: true
                    visible: root.selectedRotating
                    editor: root
                }

                WallpaperBuiltInCard {
                    Layout.fillWidth: true
                    editor: root
                }

                WallpaperLibraryCard {
                    Layout.fillWidth: true
                    editor: root
                }

                WallpaperTransitionCard {
                    Layout.fillWidth: true
                    editor: root
                }

                Card {
                    contentItem: ColumnLayout {
                        spacing: 12
                        Label {
                            Layout.fillWidth: true
                            objectName: "wallpaperRuntimeTitle"
                            text: root.runtimeTitle
                            color: root.runtimeWarning ? ShellTheme.warning : ShellTheme.onSurface
                            font.pixelSize: 16
                            font.weight: Font.DemiBold
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                        Label {
                            Layout.fillWidth: true
                            text: root.runtime.available && root.runtime.message.length > 0 ? root.runtime.message : qsTr("Saving does not start a stopped shell. Enabled wallpaper preferences take effect when HyprShelld is running.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            textFormat: Text.PlainText
                        }
                        Repeater {
                            model: root.runtime.outputs
                            delegate: ColumnLayout {
                                id: outputStatus
                                required property var modelData
                                Layout.fillWidth: true
                                spacing: 3
                                Label {
                                    Layout.fillWidth: true
                                    text: outputStatus.modelData.name + " · " + (outputStatus.modelData.status || "")
                                    color: ShellTheme.onSurface
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    font.weight: Font.Medium
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: outputStatus.modelData.reportedPath ? qsTr("Reported: %1").arg(outputStatus.modelData.reportedPath) : outputStatus.modelData.message || qsTr("No active image reported")
                                    color: ShellTheme.onSurfaceMuted
                                    wrapMode: Text.WrapAnywhere
                                    textFormat: Text.PlainText
                                    font.pixelSize: 12
                                }
                                Label {
                                    Layout.fillWidth: true
                                    visible: !!outputStatus.modelData.reportedPath && !!outputStatus.modelData.message
                                    text: outputStatus.modelData.message || ""
                                    color: ShellTheme.onSurfaceMuted
                                    wrapMode: Text.Wrap
                                    textFormat: Text.PlainText
                                    font.pixelSize: 12
                                }
                            }
                        }
                        Label {
                            Layout.fillWidth: true
                            visible: root.runtime.available && root.runtime.outputs.length > 0
                            text: qsTr("hyprpaper reports image paths, not frame presentation or verified fitting. Displays may update independently.")
                            color: ShellTheme.onSurfaceMuted
                            wrapMode: Text.Wrap
                            font.pixelSize: 12
                        }
                        Flow {
                            Layout.fillWidth: true
                            spacing: 8
                            ShellButton {
                                objectName: "wallpaperRetryButton"
                                text: qsTr("Retry saved wallpapers")
                                implicitHeight: 44
                                visible: root.runtimeWarning
                                enabled: root.runtime.available && !root.runtime.busy && !root.draftDirty && !root.saving && !root.validating && !root.externalChangeWhileEditing
                                onClicked: root.runtime.retry()
                            }
                            ShellButton {
                                objectName: "wallpaperRefreshDisplaysButton"
                                text: qsTr("Refresh displays")
                                implicitHeight: 44
                                enabled: !root.runtime.busy
                                onClicked: root.runtime.refreshDisplays()
                            }
                        }
                    }
                }

                Label {
                    Layout.fillWidth: true
                    objectName: "wallpaperSaveNotice"
                    text: root.validationPurpose === "save" ? qsTr("Checking selected images before saving…") : root.saving ? qsTr("Saving wallpaper preferences…") : root.saveNotice || (root.draftDirty ? qsTr("Unsaved wallpaper changes") : qsTr("No unsaved wallpaper changes"))
                    color: ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
                Flow {
                    Layout.fillWidth: true
                    Layout.bottomMargin: 28
                    spacing: 8
                    ShellButton {
                        objectName: "wallpaperSaveButton"
                        text: root.draft.enabled && root.runtime.available ? qsTr("Save && apply") : qsTr("Save preferences")
                        implicitHeight: 44
                        enabled: root.saveEnabled
                        highlighted: true
                        onClicked: root.save()
                    }
                    ShellButton {
                        objectName: "wallpaperDiscardButton"
                        text: qsTr("Discard changes")
                        implicitHeight: 44
                        enabled: root.configAvailable && root.draftDirty && !root.operationBusy && !root.saving && root.validationPurpose !== "save"
                        onClicked: root.loadCurrent()
                    }
                    ShellButton {
                        objectName: "wallpaperResetButton"
                        text: qsTr("Reset…")
                        implicitHeight: 44
                        enabled: root.resetEnabled
                        onClicked: resetDialog.open()
                    }
                }
            }
        }
    }
}
