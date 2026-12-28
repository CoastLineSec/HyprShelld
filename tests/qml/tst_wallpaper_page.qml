pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "WallpaperPage"
    when: windowShown

    Component {
        id: hostComponent
        Window {
            id: host
            width: 850
            height: 720
            visible: true
            color: ShellTheme.canvas
            property alias page: page
            property alias config: config
            property alias runtime: runtime
            property alias library: library
            property alias fixtureImage: fixtureImage
            Canvas {
                id: fixtureImage
                width: 4
                height: 4
                visible: false
                function imageData(color) {
                    const context = getContext("2d");
                    context.fillStyle = color;
                    context.fillRect(0, 0, width, height);
                    return toDataURL("image/png");
                }
            }
            QtObject {
                id: config
                property bool available: true
                property bool wallpaperSupported: true
                property bool wallpaperRotationSupported: true
                property bool effectiveAppearanceSupported: true
                property string effectiveAppearanceMode: "dark"
                property bool busy: false
                property string revisionToken: "9"
                property string lastErrorMessage: ""
                property string lastErrorOperation: ""
                property var wallpaperSettings: ({
                        enabled: false,
                        default: {
                            path: "",
                            fit: "cover"
                        },
                        outputs: {}
                    })
                property int saveCount: 0
                property int resetCount: 0
                property string requestedRevision: ""
                property var requestedSettings: null
                property bool failSave: false
                function setWallpaper(settings, expectedRevision) {
                    ++saveCount;
                    requestedRevision = expectedRevision;
                    requestedSettings = settings;
                    busy = true;
                    Qt.callLater(() => {
                        if (failSave) {
                            lastErrorOperation = "wallpaper";
                            lastErrorMessage = "Cannot persist wallpaper preferences.";
                        } else {
                            wallpaperSettings = JSON.parse(JSON.stringify(settings));
                            revisionToken = String(Number(revisionToken) + 1);
                        }
                        busy = false;
                    });
                }
                function resetWallpaper(expectedRevision) {
                    ++resetCount;
                    setWallpaper({
                        enabled: false,
                        default: {
                            path: "",
                            fit: "cover"
                        },
                        outputs: {}
                    }, expectedRevision);
                }
            }
            QtObject {
                id: runtime
                property bool available: false
                property bool busy: false
                property string status: "shell-stopped"
                property string message: ""
                property string transitionMessage: ""
                property string builtInLightPath: ""
                property string builtInDarkPath: ""
                property bool rotationSupported: true
                property string revisionToken: "10"
                property var rotations: []
                property var steps: []
                function stepRotation(assignment, direction, revision) {
                    steps = steps.concat([{ assignment: assignment, direction: direction, revision: revision }]);
                }
                property var displays: [
                    {
                        name: "DP-1",
                        description: "Landscape display",
                        width: 1920,
                        height: 1080
                    },
                    {
                        name: "HDMI-A-1",
                        description: "Portrait display",
                        width: 1080,
                        height: 1920
                    }
                ]
                property var outputs: []
                property var requests: []
                property int nextToken: 0
                property int retryCount: 0
                property int refreshCount: 0
                property string previewImageSource: ""
                signal validationFinished(int token, string path, bool valid, string message)
                function validateImage(path) {
                    const token = ++nextToken;
                    requests = requests.concat([
                        {
                            token: token,
                            path: path
                        }
                    ]);
                    return token;
                }
                function completeLast(valid = true, detail = "") {
                    const request = requests[requests.length - 1];
                    validationFinished(request.token, request.path, valid, detail);
                }
                function previewUrl(path) {
                    return previewImageSource;
                }
                function localFilePath(url) {
                    return decodeURIComponent(url.toString().replace("file://", ""));
                }
                function retry() {
                    ++retryCount;
                }
                function refreshDisplays() {
                    ++refreshCount;
                }
            }
            QtObject {
                id: library
                property bool active: false
                property string folder: ""
                property var entries: []
                property bool busy: false
                property string errorMessage: ""
                property string notice: ""
                property int page: 0
                property int pageCount: 0
                property int totalCount: 0
                property int refreshCount: 0
                property int nextCount: 0
                property int previousCount: 0
                property string generationToken: "1"
                function refresh() {
                    ++refreshCount;
                    generationToken = String(Number(generationToken) + 1);
                }
                function previousPage() {
                    ++previousCount;
                    --library.page;
                    generationToken = String(Number(generationToken) + 1);
                }
                function nextPage() {
                    ++nextCount;
                    ++library.page;
                    generationToken = String(Number(generationToken) + 1);
                }
                function localFolderPath(url) {
                    const value = url.toString();
                    return value.startsWith("file:///") ? decodeURIComponent(value.substring(7)) : "";
                }
            }
            Settings.WallpaperPage {
                id: page
                anchors.fill: parent
                configuration: config
                runtime: runtime
                library: library
                active: true
                function chooseImage(field) {
                    pickerField = field;
                }
                function chooseFolder(forRotation = false) {
                    folderPickerForRotation = forRotation;
                    folderPickerContext = folderContext();
                }
            }
        }
    }

    function host() {
        const item = createTemporaryObject(hostComponent, testCase);
        verify(item !== null);
        wait(0);
        compare(item.page.initialized, true);
        return item;
    }
    function saved(item, value) {
        item.config.wallpaperSettings = value;
        item.config.revisionToken = "10";
        wait(0);
    }
    function init() {
        ShellTheme.previewMode = "dark";
    }
    function cleanup() {
        ShellTheme.previewMode = "";
    }

    Component {
        id: reader
        Settings.DesktopWallpaper { connector: "DP-1" }
    }
    function test_desktopTracksDraftDiscardAndDisplayWithoutApplying() {
        const item = host();
        item.page.active = false;
        const settings = item.page.defaults();
        settings.enabled = true;
        settings.default.path = "/tmp/default.png";
        settings.outputs["DP-1"] = {
            mode: "appearance", path: "", fit: "contain",
            lightPath: "/tmp/day.png", darkPath: "/tmp/night.jpg"
        };
        saved(item, settings);
        const view = createTemporaryObject(reader, testCase, {configuration: item.config, runtime: item.runtime});
        verify(view);
        compare(view.light.path, "/tmp/day.png");
        compare(view.dark.path, "/tmp/night.jpg");
        compare(view.fit, "contain");
        compare(view.shared, false);
        view.connector = "HDMI-A-1";
        compare(view.light.path, "/tmp/default.png");
        compare(view.shared, true);
        compare(view.second.path, "");
        const changed = item.page.copy(settings);
        changed.default.path = "/tmp/new.png";
        changed.default.fit = "tile";
        view.draft = changed;
        compare(view.fit, "tile");
        compare(view.light.path, "/tmp/new.png");
        view.draft = null;
        compare(view.light.path, "/tmp/default.png");
        compare(view.fit, "cover");
        item.config.available = false;
        compare(view.managed, false);
        compare(view.first.path, "");
        compare(view.ready, false);
        compare(item.runtime.requests.length, 0);
        compare(item.config.saveCount, 0);
    }
    function test_desktopIgnoresStaleRotationsAndUnrelatedFolders() {
        const item = host();
        rotation(item, true);
        const view = createTemporaryObject(reader, testCase, {configuration: item.config, runtime: item.runtime});
        compare(view.light.path, "/tmp/wallpapers/one.png");
        item.runtime.rotations = [{name: "", path: "/tmp/wallpapers/two.png", status: "ready"}];
        compare(view.light.path, "/tmp/wallpapers/two.png");
        item.runtime.rotations = [{name: "", path: "/tmp/wallpapers/two.png", status: "failed"}];
        compare(view.light.path, "/tmp/wallpapers/two.png");
        const changed = item.page.copy(item.config.wallpaperSettings);
        changed.default.rotation.folder = "/tmp/other";
        view.draft = changed;
        compare(view.light.path, "");
        view.draft = null;
        item.runtime.revisionToken = "9";
        compare(view.light.path, "");
        item.runtime.revisionToken = "10";
        compare(view.light.path, "/tmp/wallpapers/two.png");
        item.runtime.available = false;
        compare(view.light.path, "");
        compare(item.runtime.steps.length, 0);
        compare(item.runtime.retryCount, 0);
        compare(item.config.saveCount, 0);
    }
    function test_desktopFallbackIsSpecificToTheAcceptedAppearance() {
        const item = host();
        item.page.active = false;
        const settings = item.page.defaults();
        settings.enabled = true;
        settings.default.path = "/tmp/default.png";
        settings.outputs["DP-1"] = {
            mode: "appearance", path: "", fit: "contain",
            lightPath: "/tmp/day.png", darkPath: "/tmp/missing.jpg"
        };
        saved(item, settings);
        item.runtime.available = true;
        item.runtime.outputs = [{ name: "DP-1", status: "fallback" }];
        const view = createTemporaryObject(reader, testCase, {configuration: item.config, runtime: item.runtime});
        compare(view.light.path, "/tmp/day.png");
        compare(view.dark.path, "/tmp/default.png");
        compare(view.fit, "cover");
        view.active = false;
        compare(view.light.path, "");
        compare(view.dark.path, "");
        view.active = true;
        item.runtime.revisionToken = "9";
        compare(view.dark.path, "/tmp/missing.jpg");
        view.draft = item.page.defaults();
        compare(view.light.path, "");
        compare(view.dark.path, "");
    }

    function rotation(item, paused = false) {
        const settings = item.page.defaults();
        settings.enabled = true;
        settings.default.mode = "rotation";
        settings.default.rotation.folder = "/tmp/wallpapers";
        settings.default.rotation.paused = paused;
        settings.folders = ["/tmp/wallpapers"];
        saved(item, settings);
        item.runtime.available = true;
        item.runtime.status = "ready";
        item.runtime.revisionToken = "10";
        item.runtime.rotations = [{ name: "", path: "/tmp/wallpapers/one.png", paused: paused,
            status: paused ? "paused" : "ready", message: "", nextChange: paused ? "" : "2026-09-10T09:00:00-04:00" }];
        wait(0);
        while (item.page.validating)
            item.runtime.completeLast();
    }
    function test_rotationDefaultsAndInactiveModeRetention() {
        const item = host();
        compare(item.page.draft.default.rotation, item.page.rotationDefaults());
        item.page.choosePath("/tmp/retained.png");
        item.page.setMode(2);
        compare(item.page.selectedRotating, true);
        item.page.setRotation("folder", "/tmp/collection");
        item.page.setRotation("intervalMinutes", 17);
        item.page.setRotation("dailyTime", "21:45");
        item.page.setRotation("schedule", "daily");
        item.page.setRotation("paused", true);
        item.page.setMode(1);
        compare(item.page.draft.default.rotation.folder, "/tmp/collection");
        item.page.setMode(0);
        compare(item.page.draft.default.path, "/tmp/retained.png");
        item.page.setMode(2);
        compare(item.page.draft.default.rotation, { folder: "/tmp/collection", schedule: "daily", intervalMinutes: 17, dailyTime: "21:45", paused: true });
        compare(item.config.saveCount, 0);
        compare(item.runtime.steps.length, 0);
    }
    function test_rotationValidation_data() {
        return [
            { tag: "zero", field: "intervalMinutes", value: 0 },
            { tag: "fraction", field: "intervalMinutes", value: 1.5 },
            { tag: "too-long", field: "intervalMinutes", value: 1441 },
            { tag: "hour", field: "dailyTime", value: "24:00" },
            { tag: "incomplete", field: "dailyTime", value: "9:00" },
            { tag: "schedule", field: "schedule", value: "weekly" },
            { tag: "relative", field: "folder", value: "wallpapers" },
            { tag: "dot-segment", field: "folder", value: "/tmp/../wallpapers" },
            { tag: "empty-active", field: "folder", value: "" }
        ];
    }
    function test_rotationValidation(data) {
        const item = host();
        rotation(item);
        item.page.setRotation(data.field, data.value);
        compare(item.page.draftValid, false);
        compare(item.page.saveEnabled, false);
        item.page.save();
        compare(item.config.saveCount, 0);
    }
    function test_rotationFolderSaveDoesNotDecodeDirectoryOrEnable() {
        const item = host();
        item.page.setMode(2);
        compare(item.page.draftValid, true);
        item.page.chooseFolder(true);
        item.page.acceptFolder("file:///tmp/wallpapers", item.page.folderPickerContext);
        compare(item.page.draft.default.rotation.folder, "/tmp/wallpapers");
        compare(item.page.draft.folders, ["/tmp/wallpapers"]);
        item.page.save();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.saveCount, 1);
        compare(item.config.wallpaperSettings.enabled, false);
        compare(item.runtime.requests.length, 0);
        compare(item.runtime.steps.length, 0);
        item.page.removeLibraryFolder();
        compare(item.page.draft.default.rotation.folder, "/tmp/wallpapers");
        compare(item.page.draft.folders, []);
    }
    function test_rotationFolderChooserRejectsChangedAssignment() {
        const item = host();
        item.page.setMode(2);
        item.page.chooseFolder(true);
        const context = item.page.folderPickerContext;
        item.page.selectMonitor("DP-1");
        item.page.acceptFolder("file:///tmp/wallpapers", context);
        compare(item.page.draft.default.rotation.folder, "");
        compare(item.page.draft.folders, []);
    }
    function test_rotationRuntimePreviewAndLibraryAreSeparate() {
        const item = host();
        rotation(item);
        compare(item.page.selectedPreviewPath, "/tmp/wallpapers/one.png");
        compare(item.page.validatedPreviewPath, "/tmp/wallpapers/one.png");
        compare(item.page.librarySelectionEnabled, false);
        verify(item.runtime.requests.every(request => request.path !== "/tmp/wallpapers"));
        item.runtime.revisionToken = "9";
        compare(item.page.selectedPreviewPath, "");
        item.runtime.revisionToken = "10";
        item.page.setRotation("folder", "/tmp/another");
        compare(item.page.selectedPreviewPath, "");
        compare(item.page.rotationActionsEnabled, false);
    }
    function test_rotationSavedStatusWaitsForMatchingRuntime() {
        const item = host();
        rotation(item);
        const nextChange = findChild(item, "wallpaperRotationNextChange");
        verify(nextChange.visible);
        item.config.revisionToken = "11";
        item.page.stepRotation(1);
        item.page.pauseRotation();
        compare(item.runtime.steps.length, 0);
        compare(item.config.saveCount, 0);
        compare(item.page.selectedRotation, null);
        compare(nextChange.visible, false);
        tryCompare(item.page, "draftRevision", "11");
        compare(item.page.rotationActionsEnabled, false);
        item.runtime.revisionToken = "11";
        while (item.page.validating)
            item.runtime.completeLast();
        verify(item.page.rotationActionsEnabled);
        verify(nextChange.visible);
    }
    function test_rotationManualPausedNavigationIsRevisionGuarded() {
        const item = host();
        rotation(item, true);
        verify(item.page.rotationActionsEnabled);
        item.page.stepRotation(-1);
        item.page.stepRotation(1);
        item.page.stepRotation(0);
        compare(item.runtime.steps, [{ assignment: "", direction: -1, revision: "10" }, { assignment: "", direction: 1, revision: "10" }]);
        compare(item.page.draft.default.rotation.paused, true);
        compare(item.config.saveCount, 0);
        item.runtime.revisionToken = "9";
        item.page.stepRotation(1);
        compare(item.runtime.steps.length, 2);
        item.runtime.revisionToken = "10";
        item.runtime.busy = true;
        item.page.stepRotation(1);
        compare(item.runtime.steps.length, 2);
        item.runtime.busy = false;
        item.runtime.available = false;
        item.page.stepRotation(1);
        compare(item.runtime.steps.length, 2);
    }
    function test_rotationPauseOnlySaveWorksWithOfflineOtherImage() {
        const item = host();
        rotation(item);
        const settings = item.page.copy(item.config.wallpaperSettings);
        settings.outputs["DP-1"] = { path: "/offline/other.png", fit: "cover" };
        saved(item, settings);
        while (item.page.validating)
            item.runtime.completeLast();
        const requests = item.runtime.requests.length;
        verify(item.page.rotationPauseEnabled);
        item.page.pauseRotation();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.saveCount, 1);
        compare(item.config.requestedRevision, "10");
        compare(item.config.wallpaperSettings.default.rotation.paused, true);
        compare(item.config.wallpaperSettings.outputs["DP-1"].path, "/offline/other.png");
        verify(item.runtime.requests.slice(requests).every(request => request.path !== "/offline/other.png"));
        compare(item.runtime.steps.length, 0);
    }
    function test_rotationDraftPauseCannotApplyUnrelatedDraft() {
        const item = host();
        rotation(item);
        item.page.setRotation("intervalMinutes", 18);
        item.page.pauseRotation();
        item.page.stepRotation(1);
        compare(item.config.saveCount, 0);
        compare(item.runtime.steps.length, 0);
        compare(item.page.draft.default.rotation.paused, false);
        item.page.setRotation("paused", true);
        item.page.save();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.wallpaperSettings.default.rotation.intervalMinutes, 18);
        compare(item.config.wallpaperSettings.default.rotation.paused, true);
    }
    function test_rotationOutputIsolationAndInheritance() {
        const item = host();
        rotation(item);
        item.page.selectMonitor("DP-1");
        compare(item.page.selectedRotating, true);
        compare(item.page.rotationPauseEnabled, false);
        item.page.stepRotation(1);
        compare(item.runtime.steps.length, 0);
        item.page.setOverride(true);
        item.page.setRotation("folder", "/tmp/portrait");
        item.page.setRotation("schedule", "daily");
        compare(item.page.draft.default.rotation.folder, "/tmp/wallpapers");
        compare(item.page.draft.outputs["DP-1"].rotation.folder, "/tmp/portrait");
        item.page.setOverride(false);
        compare(item.page.selectedAssignment.rotation.folder, "/tmp/wallpapers");
    }
    function test_rotationUnsupportedAndStoppedRemainPassive() {
        const item = host();
        item.config.wallpaperRotationSupported = false;
        item.page.setMode(2);
        compare(item.page.selectedRotating, false);
        compare(item.page.modeIds, ["static", "appearance"]);
        item.config.wallpaperRotationSupported = true;
        rotation(item);
        item.runtime.available = false;
        compare(item.page.rotationActionsEnabled, false);
        item.page.pauseRotation();
        tryCompare(item.config, "saveCount", 1);
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.wallpaperSettings.default.rotation.paused, true);
        compare(item.runtime.steps.length, 0);
        item.page.reset();
        tryCompare(item.page, "saving", false);
        compare(item.page.draft.default.rotation, item.page.rotationDefaults());
        compare(item.page.draft.enabled, false);
    }
    function test_rotationControlsCompactKeyboardAndRtl_data() {
        return [{ tag: "ltr", direction: Qt.LeftToRight }, { tag: "rtl", direction: Qt.RightToLeft }];
    }
    function test_rotationControlsCompactKeyboardAndRtl(data) {
        const item = host();
        item.width = 423;
        item.height = 480;
        item.page.layoutDirection = data.direction;
        rotation(item, true);
        const next = findChild(item, "wallpaperRotationNextButton");
        reveal(item, next);
        next.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(item.runtime.steps.length, 1);
        item.page.setRotation("schedule", "daily");
        const time = findChild(item, "wallpaperRotationDailyTime");
        for (const control of [time, findChild(item, "wallpaperRotationFolderSelector"), next]) {
            reveal(item, control);
            const position = control.mapToItem(item.page, 0, 0);
            verify(position.x >= 0 && position.x + control.width <= item.width);
            verify(control.height >= 44);
        }
        const hour = findChild(time, "wallpaperRotationDailyTimeHour");
        const minute = findChild(time, "wallpaperRotationDailyTimeMinute");
        hour.forceActiveFocus();
        keyClick(Qt.Key_Home);
        for (let index = 0; index < (time.twelveHour ? 9 : 22); ++index)
            keyClick(Qt.Key_Down);
        minute.forceActiveFocus();
        keyClick(Qt.Key_Home);
        for (let index = 0; index < 30; ++index)
            keyClick(Qt.Key_Down);
        if (time.twelveHour) {
            findChild(time, "wallpaperRotationDailyTimePeriod").forceActiveFocus();
            keyClick(Qt.Key_End);
        }
        compare(item.page.draft.default.rotation.dailyTime, "22:30");
        compare(item.config.saveCount, 0);
    }
    function test_defaultsNeverActivateOrReadImages() {
        const item = host();
        compare(item.page.draft.enabled, false);
        compare(item.page.draftDirty, false);
        compare(item.runtime.requests.length, 0);
        compare(item.runtime.retryCount, 0);
        compare(item.config.saveCount, 0);
        compare(item.page.fitIds, ["cover", "contain", "tile"]);
        compare(item.page.currentRuntimeStatus, "shell-stopped");
        compare(item.page.displayChoices.length, 3);
        compare(item.page.draft.default.mode, "static");
        compare(item.page.draft.default.lightPath, "");
        compare(item.page.draft.default.darkPath, "");
        compare(item.page.draft.folders, []);
        compare(item.page.draft.transition, { effect: "crossfade", durationMs: 500, direction: "left" });
        compare(item.library.active, false);
        compare(item.library.folder, "");
    }
    function test_transitionPreferencesSaveWithoutRecheckingRetainedImage() {
        const item = host();
        saved(item, { enabled: true, default: { path: "/offline/image.png", fit: "cover" }, outputs: {}, folders: ["/offline"] });
        item.runtime.completeLast(false, "Image unavailable");
        const requests = item.runtime.requests.length;
        item.page.setTransition("effect", "wipe");
        item.page.setTransition("direction", "up");
        item.page.setTransition("durationMs", 1375);
        verify(item.page.saveEnabled);
        compare(item.page.assignmentsUnchanged, true);
        compare(item.runtime.requests.length, requests);
        item.page.save();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.saveCount, 1);
        compare(item.config.requestedRevision, "10");
        compare(item.config.wallpaperSettings.transition, { effect: "wipe", durationMs: 1375, direction: "up" });
        compare(item.config.wallpaperSettings.default.path, "/offline/image.png");
        compare(item.config.wallpaperSettings.folders, ["/offline"]);
        compare(item.runtime.requests.length, requests);
        compare(item.runtime.retryCount, 0);
    }
    function test_transitionControlsRetainDormantValuesAndResetOnlyTransition() {
        const item = host();
        addFolder(item);
        item.page.setTransition("effect", "slide");
        item.page.setTransition("direction", "down");
        item.page.setTransition("durationMs", 875);
        const direction = findChild(item, "wallpaperTransitionDirectionSelector");
        const duration = findChild(item, "wallpaperTransitionDurationSpinBox");
        compare(direction.visible, true);
        item.page.setTransition("effect", "none");
        compare(direction.visible, false);
        compare(duration.enabled, false);
        compare(item.page.draft.transition.direction, "down");
        compare(item.page.draft.transition.durationMs, 875);
        item.page.setTransition("effect", "circle");
        compare(duration.enabled, true);
        item.page.resetTransition();
        compare(item.page.draft.transition, item.page.transitionDefaults());
        compare(item.page.draft.folders, ["/tmp/wallpapers"]);
        compare(item.config.saveCount, 0);
    }
    function test_transitionValidationAndConflictKeepDraft() {
        const item = host();
        for (const effect of ["none", "crossfade", "slide", "wipe", "zoom", "circle"]) {
            item.page.setTransition("effect", effect);
            compare(item.page.draft.transition.effect, effect);
        }
        for (const duration of [99, 2001, 500.5, "500", NaN])
            item.page.setTransition("durationMs", duration);
        compare(item.page.draft.transition.durationMs, 500);
        item.page.setTransition("effect", "unknown");
        item.page.setTransition("direction", "diagonal");
        compare(item.page.draft.transition.effect, "circle");
        compare(item.page.draft.transition.direction, "left");
        item.config.revisionToken = "11";
        tryCompare(item.page, "externalChangeWhileEditing", true);
        item.page.setTransition("effect", "slide");
        compare(item.page.draft.transition.effect, "circle");
        compare(findChild(item, "wallpaperTransitionEffectSelector").enabled, false);
        item.page.save();
        compare(item.config.saveCount, 0);
        item.page.loadCurrent();
        compare(item.page.draft.transition, item.page.transitionDefaults());
    }
    function test_transitionPreviewIsManualLocalAndStopsWhenHidden() {
        const item = host();
        const preview = findChild(item, "wallpaperTransitionPreview");
        tryCompare(preview, "ready", true);
        compare(preview.playing, false);
        compare(preview.sequence, 0);
        item.page.setTransition("durationMs", 2000);
        preview.play();
        tryCompare(preview.presentation, "running", true);
        item.page.active = false;
        compare(preview.playing, false);
        compare(preview.presentation.running, false);
        compare(item.runtime.requests.length, 0);
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
    }
    function test_transitionPreviewHonorsDisabledAnimationsWithoutChangingPreferences() {
        const item = host();
        const preview = findChild(item, "wallpaperTransitionPreview");
        tryCompare(preview, "ready", true);
        item.page.animationsEnabled = false;
        preview.play();
        tryCompare(preview, "showingNight", true);
        compare(preview.presentation.running, false);
        compare(item.page.draft.transition.effect, "crossfade");
        compare(item.page.draftDirty, false);
        compare(item.config.saveCount, 0);
    }
    function test_transitionPreviewButtonKeyboardAndCompactLayout() {
        const item = host();
        item.width = 423;
        item.height = 480;
        item.page.layoutDirection = Qt.RightToLeft;
        const preview = findChild(item, "wallpaperTransitionPreview");
        const play = findChild(item, "wallpaperTransitionPlayButton");
        const effect = findChild(item, "wallpaperTransitionEffectSelector");
        const duration = findChild(item, "wallpaperTransitionDurationSpinBox");
        tryCompare(preview, "ready", true);
        reveal(item, play);
        play.forceActiveFocus();
        keyClick(Qt.Key_Space);
        tryCompare(preview, "sequence", 1);
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
        for (const control of [play, effect, duration]) {
            reveal(item, control);
            const point = control.mapToItem(item.page, 0, 0);
            verify(point.x >= 0);
            verify(point.x + control.width <= item.page.width + 1);
            verify(point.y >= 0 && point.y + control.height <= item.page.height);
            verify(control.height >= 44);
        }
    }
    function addFolder(item, path = "/tmp/wallpapers") {
        item.page.acceptFolder("file://" + path, item.page.folderContext());
        wait(0);
    }
    function libraryImages(item) {
        addFolder(item);
        item.library.entries = [
            {
                path: "/tmp/wallpapers/one.png",
                fileName: "one.png",
                thumbnail: "",
                status: "ready",
                message: ""
            },
            {
                path: "/tmp/wallpapers/two.jpg",
                fileName: "two.jpg",
                thumbnail: "",
                status: "loading",
                message: ""
            }
        ];
        item.library.totalCount = 26;
        item.library.pageCount = 2;
        tryVerify(() => libraryTile(item, 0) !== null);
    }
    function libraryTile(item, index) {
        // Repeater delegates are visually parented to the grid, not QObject
        // descendants of the test host. Inspect their actual visual parent.
        for (const child of findChild(item, "wallpaperLibraryGrid").children) {
            if (child.objectName === "wallpaperLibraryImage" + index)
                return child;
        }
        return null;
    }
    function reveal(item, control) {
        const flick = findChild(item.page, "wallpaperScrollView").contentItem;
        flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, control.mapToItem(flick.contentItem, 0, 0).y - 40));
        wait(20);
    }
    function test_folderDraftAddRemoveDiscardDoesNotTouchAssignments() {
        const item = host();
        item.page.choosePath("/tmp/retained.png");
        const before = JSON.stringify(item.page.draft.default);
        const requests = item.runtime.requests.length;
        addFolder(item);
        addFolder(item, "/tmp/second");
        compare(item.page.draft.folders, ["/tmp/wallpapers", "/tmp/second"]);
        compare(item.library.folder, "/tmp/second");
        compare(item.library.active, true);
        compare(item.runtime.requests.length, requests);
        item.page.removeLibraryFolder();
        compare(item.page.draft.folders, ["/tmp/wallpapers"]);
        compare(item.library.folder, "/tmp/wallpapers");
        compare(JSON.stringify(item.page.draft.default), before);
        compare(item.page.draft.enabled, false);
        compare(item.config.saveCount, 0);
        item.page.loadCurrent();
        compare(item.page.draft.folders, []);
        compare(item.library.active, false);
        compare(item.library.folder, "");
    }
    function test_folderOnlySaveSkipsUnchangedMissingImages() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/missing.png",
                fit: "cover"
            },
            outputs: {}
        });
        item.runtime.completeLast(false, "The saved image is missing.");
        const requests = item.runtime.requests.length;
        addFolder(item);
        item.page.save();
        tryCompare(item.config, "saveCount", 1);
        tryCompare(item.page, "draftDirty", false);
        compare(item.runtime.requests.length, requests);
        compare(item.config.requestedSettings.folders, ["/tmp/wallpapers"]);
        compare(item.config.requestedRevision, "10");
        compare(item.config.requestedSettings.default.path, "/tmp/missing.png");
    }
    function test_folderOnlySaveKeepsUnsupportedUnchangedPair() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "",
                fit: "cover",
                mode: "appearance",
                lightPath: "/tmp/day.png",
                darkPath: "/tmp/night.png"
            },
            outputs: {}
        });
        item.config.effectiveAppearanceSupported = false;
        addFolder(item);
        compare(item.page.saveEnabled, true);
        item.page.save();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.saveCount, 1);
        compare(item.config.requestedSettings.default.mode, "appearance");
    }
    function test_folderOnlySavePreservesPendingPreview() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/image.png",
                fit: "cover"
            },
            outputs: {}
        });
        const request = item.runtime.requests[item.runtime.requests.length - 1];
        addFolder(item);
        item.page.save();
        tryCompare(item.page, "saving", false);
        compare(item.config.saveCount, 1);
        compare(item.page.pendingValidationToken, request.token);
        item.runtime.completeLast();
        compare(item.page.validatedPreviewPath, "/tmp/image.png");
        compare(item.page.draftDirty, false);
    }
    function test_pendingPreviewRestartsAfterAuthorityReconnect() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/image.png",
                fit: "cover"
            },
            outputs: {}
        });
        const token = item.page.pendingValidationToken;
        verify(token > 0);
        item.config.available = false;
        compare(item.page.pendingValidationToken, 0);
        item.config.available = true;
        tryVerify(() => item.page.pendingValidationToken > token);
        item.runtime.completeLast();
        compare(item.page.validatedPreviewPath, "/tmp/image.png");
    }
    function test_pendingPreviewRestartsAfterConflictLoadCurrent() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/image.png",
                fit: "cover"
            },
            outputs: {}
        });
        const token = item.page.pendingValidationToken;
        addFolder(item);
        item.config.revisionToken = "11";
        tryCompare(item.page, "externalChangeWhileEditing", true);
        compare(item.page.pendingValidationToken, 0);
        item.page.loadCurrent();
        verify(item.page.pendingValidationToken > token);
        item.runtime.completeLast();
        compare(item.page.validatedPreviewPath, "/tmp/image.png");
        compare(item.page.draft.folders, []);
    }
    function test_folderLimitDuplicateAndInvalidUrl() {
        const item = host();
        addFolder(item);
        addFolder(item);
        compare(item.page.draft.folders.length, 1);
        item.page.acceptFolder("https://example.invalid/pictures", item.page.folderContext());
        compare(item.page.draft.folders.length, 1);
        verify(item.page.localError.length > 0);
        for (let index = 1; index < 16; ++index)
            addFolder(item, "/tmp/folder-" + index);
        compare(item.page.draft.folders.length, 16);
        compare(findChild(item, "wallpaperAddFolderButton").enabled, false);
        addFolder(item, "/tmp/overflow");
        compare(item.page.draft.folders.length, 16);
    }
    function test_folderChooserClickAndStaleAcceptance() {
        const item = host();
        const button = findChild(item, "wallpaperAddFolderButton");
        reveal(item, button);
        mouseClick(button);
        compare(item.page.folderPickerContext, item.page.folderContext());
        const context = item.page.folderPickerContext;
        item.page.loadCurrent();
        item.page.acceptFolder("file:///tmp/stale", context);
        compare(item.page.draft.folders, []);
        const activeContext = item.page.folderContext();
        item.page.active = false;
        item.page.active = true;
        item.page.acceptFolder("file:///tmp/stale", activeContext);
        compare(item.page.draft.folders, []);
    }
    function test_folderLibrarySuspendsOffPageAndUnavailable() {
        const item = host();
        addFolder(item);
        compare(item.library.active, true);
        item.page.active = false;
        compare(item.library.active, false);
        item.page.active = true;
        compare(item.library.active, true);
        item.config.available = false;
        compare(item.library.active, false);
        compare(findChild(item, "wallpaperAddFolderButton").enabled, false);
        item.config.available = true;
        wait(0);
        compare(item.library.active, true);
        item.page.selectedLibraryFolder = "/tmp/not-in-draft";
        compare(item.library.active, false);
        compare(item.library.folder, "");
    }
    function test_libraryClickEditsDraftOnly() {
        const item = host();
        libraryImages(item);
        const tile = libraryTile(item, 0);
        reveal(item, tile);
        mouseClick(tile);
        compare(item.page.draft.default.path, "/tmp/wallpapers/one.png");
        compare(tile.selectedImage, true);
        compare(item.page.draft.enabled, false);
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
        compare(libraryTile(item, 1).enabled, false);
        const image = findChild(tile, "wallpaperLibraryThumbnail0");
        compare(image.cache, false);
        verify(image.sourceSize.width <= 320);
    }
    function test_libraryPairsRequireExplicitTargetAndRetainOtherPaths() {
        const item = host();
        pair(item);
        libraryImages(item);
        compare(item.page.librarySelectionEnabled, false);
        const target = findChild(item, "wallpaperLibraryLightTarget");
        reveal(item, target);
        mouseClick(target);
        compare(item.page.libraryTarget, "lightPath");
        compare(item.page.librarySelectionEnabled, true);
        const tile = libraryTile(item, 0);
        reveal(item, tile);
        mouseClick(tile);
        compare(item.page.draft.default.lightPath, "/tmp/wallpapers/one.png");
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
        compare(item.config.effectiveAppearanceMode, "dark");
        item.page.selectMonitor("DP-1");
        compare(item.page.libraryTarget, "");
        compare(item.page.librarySelectionEnabled, false);
        item.page.setOverride(true);
        item.page.chooseLibraryTarget("darkPath");
        item.page.chooseLibraryImage("/tmp/wallpapers/one.png", item.page.libraryContext());
        compare(item.page.draft.outputs["DP-1"].darkPath, "/tmp/wallpapers/one.png");
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
        item.page.setMode(0);
        compare(item.page.libraryTarget, "");
    }
    function test_libraryRejectsStaleFolderTargetAndInventoryContexts() {
        const item = host();
        libraryImages(item);
        const context = item.page.libraryContext();
        item.library.refresh();
        item.page.chooseLibraryImage("/tmp/wallpapers/one.png", context);
        compare(item.page.draft.default.path, "");
        const nextContext = item.page.libraryContext();
        addFolder(item, "/tmp/other");
        item.page.chooseLibraryImage("/tmp/wallpapers/one.png", nextContext);
        compare(item.page.draft.default.path, "");
        item.page.selectLibraryFolder("/tmp/wallpapers");
        pair(item);
        item.page.chooseLibraryTarget("lightPath");
        const targetContext = item.page.libraryContext();
        item.page.chooseLibraryTarget("darkPath");
        item.page.chooseLibraryImage("/tmp/wallpapers/one.png", targetContext);
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
    }
    function test_libraryFocusSurvivesThumbnailUpdateAndKeyboardSelects() {
        const item = host();
        libraryImages(item);
        const tile = libraryTile(item, 0);
        reveal(item, tile);
        tile.forceActiveFocus();
        verify(tile.activeFocus);
        const entries = item.library.entries.slice();
        entries[1] = {
            path: "/tmp/wallpapers/two.jpg",
            fileName: "two.jpg",
            thumbnail: "",
            status: "ready",
            message: ""
        };
        item.library.entries = entries;
        wait(0);
        compare(libraryTile(item, 0), tile);
        verify(tile.activeFocus);
        keyClick(Qt.Key_Return);
        compare(item.page.draft.default.path, "/tmp/wallpapers/one.png");
        compare(item.config.saveCount, 0);
    }
    function test_libraryReadyPressSurvivesOtherThumbnailButNotRefresh() {
        const item = host();
        libraryImages(item);
        const tile = libraryTile(item, 0);
        reveal(item, tile);
        mousePress(tile);
        const entries = item.library.entries.slice();
        entries[1] = {
            path: "/tmp/wallpapers/two.jpg",
            fileName: "two.jpg",
            thumbnail: "",
            status: "ready",
            message: ""
        };
        item.library.entries = entries;
        mouseRelease(tile);
        compare(item.page.draft.default.path, "/tmp/wallpapers/one.png");
        item.page.choosePath("/tmp/retained.png");
        mousePress(tile);
        item.library.refresh();
        mouseRelease(tile);
        compare(item.page.draft.default.path, "/tmp/retained.png");
    }
    function test_libraryPagingRefreshAndErrorStates() {
        const item = host();
        libraryImages(item);
        const next = findChild(item, "wallpaperLibraryNextPage");
        const previous = findChild(item, "wallpaperLibraryPreviousPage");
        compare(previous.enabled, false);
        compare(next.enabled, true);
        reveal(item, next);
        mouseClick(next);
        compare(item.library.page, 1);
        compare(next.enabled, false);
        mouseClick(previous);
        compare(item.library.page, 0);
        item.library.busy = true;
        compare(next.enabled, true);
        compare(findChild(item, "wallpaperRefreshFolderButton").enabled, true);
        item.library.busy = false;
        const refresh = findChild(item, "wallpaperRefreshFolderButton");
        reveal(item, refresh);
        mouseClick(refresh);
        compare(item.library.refreshCount, 1);
        item.library.entries = [];
        item.library.errorMessage = "Folder is not accessible.";
        compare(findChild(item, "wallpaperLibraryStateMessage").text, "Folder is not accessible.");
        compare(item.config.saveCount, 0);
    }
    function test_folderConflictAndResetUseWholeWallpaperTransaction() {
        const item = host();
        addFolder(item);
        item.config.revisionToken = "10";
        tryCompare(item.page, "externalChangeWhileEditing", true);
        compare(item.page.draft.folders, ["/tmp/wallpapers"]);
        compare(item.page.saveEnabled, false);
        compare(findChild(item, "wallpaperRemoveFolderButton").enabled, false);
        item.page.loadCurrent();
        addFolder(item);
        item.page.save();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.wallpaperSettings.folders, ["/tmp/wallpapers"]);
        item.page.reset();
        tryCompare(item.page, "draftDirty", false);
        tryCompare(item.page, "saving", false);
        compare(item.page.draft.folders, []);
        compare(item.config.resetCount, 1);
    }
    function test_libraryCompactRtlGeometry_data() {
        return test_compactDarkLightRtlGeometry_data();
    }
    function test_libraryCompactRtlGeometry(data) {
        ShellTheme.previewMode = data.theme;
        const item = host();
        item.width = 423;
        item.height = 480;
        item.page.layoutDirection = data.direction;
        libraryImages(item);
        pair(item);
        item.page.chooseLibraryTarget("darkPath");
        wait(30);
        const scroll = findChild(item, "wallpaperScrollView");
        verify(scroll.contentWidth <= scroll.width);
        const first = libraryTile(item, 0);
        const second = libraryTile(item, 1);
        for (const name of ["wallpaperAddFolderButton", "wallpaperRemoveFolderButton", "wallpaperRefreshFolderButton", "wallpaperLibraryLightTarget", "wallpaperLibraryDarkTarget", "wallpaperLibraryImage0", "wallpaperLibraryImage1", "wallpaperLibraryNextPage"]) {
            const control = name === "wallpaperLibraryImage0" ? first : name === "wallpaperLibraryImage1" ? second : findChild(item, name);
            verify(control.height >= 44, name);
            const position = control.mapToItem(item.page, 0, 0);
            verify(position.x >= 0 && position.x + control.width <= item.width, name);
        }
        compare(findChild(item, "wallpaperLibraryGrid").columns, 2);
        if (data.direction === Qt.RightToLeft)
            verify(first.x > second.x);
        else
            verify(first.x < second.x);
        reveal(item, first);
        mouseClick(first);
        compare(item.page.draft.default.darkPath, "/tmp/wallpapers/one.png");
    }
    function pair(item, light = "/tmp/day.png", dark = "/tmp/night.jpg") {
        item.page.setMode(1);
        item.page.choosePath(light, "lightPath");
        item.page.choosePath(dark, "darkPath");
    }
    function builtInPaths(item) {
        item.runtime.builtInLightPath = "/usr/share/hyprshelld/wallpaper/backgrounds/quiet-peaks-light.png";
        item.runtime.builtInDarkPath = "/usr/share/hyprshelld/wallpaper/backgrounds/quiet-peaks-dark.png";
        item.page.requestPreview();
    }
    function test_builtInCatalogPreviewsDoNotSelectOrPersist() {
        const item = host();
        const before = JSON.stringify(item.page.draft);
        builtInPaths(item);
        compare(item.page.validationPaths, [item.runtime.builtInLightPath, item.runtime.builtInDarkPath]);
        compare(item.page.previewSource(item.runtime.builtInLightPath).toString(), "");
        compare(item.page.previewSource(item.runtime.builtInDarkPath).toString(), "");
        const day = item.fixtureImage.imageData("#eeeeee");
        const night = item.fixtureImage.imageData("#222222");
        item.runtime.previewImageSource = day;
        item.runtime.completeLast();
        compare(item.page.previewSource(item.runtime.builtInLightPath).toString(), day);
        compare(item.page.previewSource(item.runtime.builtInDarkPath).toString(), "");
        item.runtime.previewImageSource = night;
        item.runtime.completeLast();
        compare(item.page.previewSource(item.runtime.builtInDarkPath).toString(), night);
        compare(item.page.validationPurpose, "");
        compare(JSON.stringify(item.page.draft), before);
        compare(item.page.draftDirty, false);
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
        compare(item.runtime.available, false);
    }
    function test_builtInPairChangesOnlySelectedAssignment_data() {
        const rows = [];
        for (const monitor of ["", "DP-1"])
            for (const enabled of [false, true])
                rows.push({ tag: (monitor || "default") + "-" + enabled, monitor: monitor, enabled: enabled });
        return rows;
    }
    function test_builtInPairChangesOnlySelectedAssignment(data) {
        const item = host();
        builtInPaths(item);
        saved(item, {
            enabled: data.enabled,
            default: { path: "/tmp/retained-single.png", fit: "tile" },
            outputs: {
                "DP-1": { path: "/tmp/portrait.jpg", fit: "contain" },
                "DP-9": { path: "/offline/retained.png", fit: "cover" }
            },
            folders: ["/tmp/first-folder", "/tmp/second-folder"],
            transition: { effect: "wipe", durationMs: 1275, direction: "down" }
        });
        item.page.selectMonitor(data.monitor);
        const expected = item.page.copy(item.page.draft);
        const selected = data.monitor.length > 0 ? expected.outputs[data.monitor] : expected.default;
        selected.mode = "appearance";
        selected.lightPath = item.runtime.builtInLightPath;
        selected.darkPath = item.runtime.builtInDarkPath;
        const savedBefore = JSON.stringify(item.config.wallpaperSettings);
        item.page.useBuiltInPair();
        compare(item.page.draft, expected);
        compare(item.page.draftDirty, true);
        compare(item.page.validationPaths, [item.runtime.builtInLightPath, item.runtime.builtInDarkPath]);
        compare(JSON.stringify(item.config.wallpaperSettings), savedBefore);
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
    }
    function test_builtInPairSaveRevalidatesBothWhileManagementStaysOff() {
        const item = host();
        item.page.choosePath("/tmp/missing-inactive-single.png");
        item.page.setFit(2);
        builtInPaths(item);
        item.page.useBuiltInPair();
        item.runtime.completeLast();
        item.runtime.completeLast();
        compare(item.page.validationPurpose, "");
        const before = item.runtime.requests.length;
        item.page.save();
        compare(item.page.validationPurpose, "save");
        compare(item.runtime.requests[before].path, item.runtime.builtInLightPath);
        item.runtime.completeLast();
        compare(item.config.saveCount, 0);
        compare(item.runtime.requests[before + 1].path, item.runtime.builtInDarkPath);
        item.runtime.completeLast();
        tryCompare(item.config, "saveCount", 1);
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.requestedRevision, "9");
        compare(item.config.wallpaperSettings.enabled, false);
        compare(item.config.wallpaperSettings.default, {
            path: "/tmp/missing-inactive-single.png", fit: "tile", mode: "appearance",
            lightPath: item.runtime.builtInLightPath, darkPath: item.runtime.builtInDarkPath,
            rotation: item.page.rotationDefaults()
        });
        compare(item.runtime.requests.length, before + 2);
        compare(item.runtime.retryCount, 0);
    }
    function test_builtInInvalidImageCannotPreviewOrSave_data() {
        return [{ tag: "day", invalidIndex: 0 }, { tag: "night", invalidIndex: 1 }];
    }
    function test_builtInInvalidImageCannotPreviewOrSave(data) {
        const item = host();
        builtInPaths(item);
        const paths = [item.runtime.builtInLightPath, item.runtime.builtInDarkPath];
        for (let index = 0; index < paths.length; ++index)
            item.runtime.completeLast(index !== data.invalidIndex, index === data.invalidIndex ? "Bundled image cannot be decoded." : "");
        compare(item.page.previewSource(paths[data.invalidIndex]).toString(), "");
        compare(item.page.previewRecords[paths[data.invalidIndex]].valid, false);
        item.page.useBuiltInPair();
        item.page.save();
        if (data.invalidIndex === 1)
            item.runtime.completeLast();
        item.runtime.completeLast(false, "Bundled image cannot be decoded.");
        compare(item.config.saveCount, 0);
        compare(item.page.localError, "Bundled image cannot be decoded.");
        compare(item.page.draftDirty, true);
        compare(item.page.controlsEnabled, true);
        compare(item.runtime.retryCount, 0);
    }
    function test_builtInSelectionGuards_data() {
        return ["config-unavailable", "wallpaper-unsupported", "appearance-unsupported", "busy", "saving", "validating-save", "conflict", "inactive", "inherited", "missing-light", "missing-dark"].map(state => ({ tag: state, state: state }));
    }
    function test_builtInSelectionGuards(data) {
        const item = host();
        builtInPaths(item);
        switch (data.state) {
        case "config-unavailable": item.config.available = false; break;
        case "wallpaper-unsupported": item.config.wallpaperSupported = false; break;
        case "appearance-unsupported": item.config.effectiveAppearanceSupported = false; break;
        case "busy": item.config.busy = true; break;
        case "saving": item.page.saving = true; break;
        case "validating-save": item.page.validationPurpose = "save"; break;
        case "conflict":
            item.page.setFit(1);
            item.config.revisionToken = "10";
            tryCompare(item.page, "externalChangeWhileEditing", true);
            break;
        case "inactive": item.page.active = false; break;
        case "inherited": item.page.selectMonitor("DP-1"); break;
        case "missing-light": item.runtime.builtInLightPath = ""; break;
        case "missing-dark": item.runtime.builtInDarkPath = ""; break;
        }
        const before = JSON.stringify(item.page.draft);
        const requests = item.runtime.requests.length;
        compare(item.page.builtInPairEnabled, false);
        compare(findChild(item, "wallpaperUseBuiltInPairButton").enabled, false);
        item.page.useBuiltInPair();
        compare(JSON.stringify(item.page.draft), before);
        compare(item.runtime.requests.length, requests);
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
    }
    function test_builtInPairDiscardResetAndInheritanceRemainExplicit() {
        const item = host();
        builtInPaths(item);
        saved(item, { enabled: true, default: { path: "/tmp/original.png", fit: "contain" }, outputs: {} });
        item.page.useBuiltInPair();
        item.page.selectMonitor("DP-1");
        compare(item.page.selectedAssignment.lightPath, item.runtime.builtInLightPath);
        compare(item.page.selectedOverride, false);
        item.page.setOverride(true);
        item.page.choosePath("/tmp/override-dark.png", "darkPath");
        item.page.setOverride(false);
        compare(item.page.draft.outputs, {});
        compare(item.page.selectedAssignment.darkPath, item.runtime.builtInDarkPath);
        item.page.loadCurrent();
        compare(item.page.draftDirty, false);
        compare(item.page.draft.default.path, "/tmp/original.png");
        compare(item.page.draft.default.mode, "static");
        compare(item.config.saveCount, 0);
        item.page.selectMonitor("");
        item.page.useBuiltInPair();
        item.page.reset();
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.resetCount, 1);
        compare(item.page.draft, item.page.defaults());
        compare(item.runtime.builtInLightPath.length > 0, true);
        compare(item.runtime.retryCount, 0);
    }
    function test_builtInPairCompactKeyboardAndRtl_data() {
        return test_compactDarkLightRtlGeometry_data();
    }
    function test_builtInPairCompactKeyboardAndRtl(data) {
        ShellTheme.previewMode = data.theme;
        const item = host();
        item.width = 423;
        item.height = 480;
        item.page.layoutDirection = data.direction;
        builtInPaths(item);
        const button = findChild(item, "wallpaperUseBuiltInPairButton");
        const card = findChild(item, "wallpaperBuiltInCard");
        const grid = findChild(item, "wallpaperBuiltInGrid");
        wait(30);
        compare(grid.columns, 1);
        verify(button.height >= 44);
        const position = card.mapToItem(item.page, 0, 0);
        verify(position.x >= 0 && position.x + card.width <= item.width);
        reveal(item, button);
        const buttonPosition = button.mapToItem(item.page, 0, 0);
        verify(buttonPosition.y >= 0 && buttonPosition.y + button.height <= item.height);
        button.forceActiveFocus(Qt.TabFocusReason);
        tryCompare(button, "activeFocus", true);
        keyClick(Qt.Key_Space);
        compare(item.page.draft.default.mode, "appearance");
        compare(item.page.draft.default.lightPath, item.runtime.builtInLightPath);
        compare(item.page.draft.default.darkPath, item.runtime.builtInDarkPath);
        compare(item.page.draft.enabled, false);
        compare(item.config.saveCount, 0);
        keyClick(Qt.Key_Tab);
        verify(!button.activeFocus);
    }
    function test_pairChoiceRetainsSingleAndInactivePairValues() {
        const item = host();
        item.page.choosePath("/tmp/single.png");
        pair(item);
        compare(item.page.draft.default.path, "/tmp/single.png");
        compare(item.page.draft.default.mode, "appearance");
        item.page.setFit(2);
        item.page.setMode(0);
        compare(item.page.draft.default.lightPath, "/tmp/day.png");
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
        compare(item.page.draft.default.path, "/tmp/single.png");
        compare(item.page.draft.default.fit, "tile");
        item.page.setMode(1);
        compare(item.page.selectedPreviewPath, "/tmp/night.jpg");
        compare(item.config.saveCount, 0);
    }
    function test_pairedPreviewsUseOneSharedModeWithoutThemeOrDesktopMutation() {
        const item = host();
        pair(item);
        const lightSource = item.fixtureImage.imageData("#eeeeee");
        const darkSource = item.fixtureImage.imageData("#222222");
        item.runtime.previewImageSource = lightSource;
        item.runtime.completeLast();
        item.runtime.previewImageSource = darkSource;
        item.runtime.completeLast();
        compare(item.page.validationPurpose, "");
        compare(item.page.validatedPreviewPath, "/tmp/night.jpg");
        verify(lightSource.startsWith("data:image/png"));
        compare(item.page.previewSource("/tmp/day.png"), lightSource);
        const transition = findChild(item, "wallpaperTransitionPreview");
        tryCompare(transition, "usesPair", true);
        tryCompare(transition, "ready", true);
        compare(transition.presentation.currentSource.toString(), lightSource);
        item.page.animationsEnabled = false;
        transition.play();
        tryCompare(transition, "showingNight", true);
        compare(transition.presentation.currentSource.toString(), darkSource);
        const requestCount = item.runtime.requests.length;
        item.config.effectiveAppearanceMode = "light";
        compare(item.page.validatedPreviewPath, "/tmp/day.png");
        compare(item.page.validatedPreviewSource.toString(), lightSource);
        compare(item.runtime.requests.length, requestCount);
        compare(ShellTheme.previewMode, "dark");
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
    }
    function test_pairSaveChecksBothImagesAndKeepsInactiveSingleImage() {
        const item = host();
        item.page.choosePath("/tmp/missing-inactive.png");
        pair(item);
        item.page.setManagement(true);
        const before = item.runtime.requests.length;
        item.page.save();
        compare(item.runtime.requests[before].path, "/tmp/day.png");
        item.runtime.completeLast();
        compare(item.config.saveCount, 0);
        compare(item.runtime.requests[before + 1].path, "/tmp/night.jpg");
        item.runtime.completeLast();
        tryCompare(item.config, "saveCount", 1);
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.requestedSettings.default.path, "/tmp/missing-inactive.png");
        compare(item.config.requestedSettings.default.mode, "appearance");
        compare(item.config.requestedSettings.default.lightPath, "/tmp/day.png");
        compare(item.config.requestedSettings.default.darkPath, "/tmp/night.jpg");
        compare(item.config.requestedRevision, "9");
    }
    function test_pairSaveRejectsInvalidInactiveAppearanceImage() {
        const item = host();
        pair(item);
        item.config.effectiveAppearanceMode = "light";
        item.page.save();
        item.runtime.completeLast();
        item.runtime.completeLast(false, "Dark image is unavailable.");
        compare(item.config.saveCount, 0);
        compare(item.page.localError, "Dark image is unavailable.");
        compare(item.page.draftDirty, true);
        compare(item.page.controlsEnabled, true);
    }
    function test_pairRequiresBothPathsBeforeEnableOrOverrideSave() {
        const item = host();
        item.page.setMode(1);
        item.page.choosePath("/tmp/day.png", "lightPath");
        item.page.setManagement(true);
        compare(item.page.draftValid, false);
        verify(item.page.draftIssue.includes("light and dark"));
        item.page.setManagement(false);
        compare(item.page.draftValid, true);
        item.page.selectMonitor("DP-1");
        item.page.setOverride(true);
        compare(item.page.draftValid, false);
        verify(item.page.draftIssue.includes("DP-1"));
        item.page.choosePath("/tmp/night.jpg", "darkPath");
        compare(item.page.draftValid, true);
        compare(item.page.draft.default.darkPath, "");
    }
    function test_changedPairWhileDisabledStillChecksBothImages() {
        const item = host();
        saved(item, {
            enabled: false,
            default: {
                path: "",
                fit: "cover",
                mode: "appearance",
                lightPath: "/tmp/day.png",
                darkPath: "/tmp/night.jpg"
            },
            outputs: {}
        });
        item.page.choosePath("/tmp/new-night.jpg", "darkPath");
        item.page.save();
        compare(item.runtime.requests[item.runtime.requests.length - 1].path, "/tmp/day.png");
        item.runtime.completeLast();
        compare(item.runtime.requests[item.runtime.requests.length - 1].path, "/tmp/new-night.jpg");
        item.runtime.completeLast();
        tryCompare(item.config, "saveCount", 1);
    }
    function test_disableRetainsMissingPairWithoutRevalidation() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/single.png",
                fit: "cover",
                mode: "appearance",
                lightPath: "/tmp/gone-day.png",
                darkPath: "/tmp/gone-night.jpg"
            },
            outputs: {}
        });
        item.page.setManagement(false);
        const count = item.runtime.requests.length;
        item.page.save();
        compare(item.runtime.requests.length, count);
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.requestedSettings.default.lightPath, "/tmp/gone-day.png");
        compare(item.config.requestedSettings.default.darkPath, "/tmp/gone-night.jpg");
    }
    function test_pairAuthorityConflictRejectsSecondImageCompletion() {
        const item = host();
        pair(item);
        item.page.save();
        item.runtime.completeLast();
        const request = item.runtime.requests[item.runtime.requests.length - 1];
        item.config.revisionToken = "10";
        wait(0);
        item.runtime.validationFinished(request.token, request.path, true, "");
        compare(item.config.saveCount, 0);
        compare(item.page.externalChangeWhileEditing, true);
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
    }
    function test_pairModeChangeRejectsStalePreview() {
        const item = host();
        item.page.choosePath("/tmp/single.png");
        pair(item);
        const stale = item.runtime.requests[item.runtime.requests.length - 1];
        item.page.setMode(0);
        item.runtime.validationFinished(stale.token, stale.path, true, "");
        compare(item.page.validatedPreviewPath, "");
        item.runtime.completeLast();
        compare(item.page.validatedPreviewPath, "/tmp/single.png");
    }
    function test_singleModeSaveDoesNotDecodeRetainedPair() {
        const item = host();
        pair(item, "/tmp/missing-day.png", "/tmp/missing-night.jpg");
        item.page.setMode(0);
        item.page.choosePath("/tmp/single.png");
        item.page.setManagement(true);
        const count = item.runtime.requests.length;
        item.page.save();
        compare(item.runtime.requests[count].path, "/tmp/single.png");
        item.runtime.completeLast();
        tryCompare(item.config, "saveCount", 1);
        compare(item.config.requestedSettings.default.mode, "static");
        compare(item.config.requestedSettings.default.lightPath, "/tmp/missing-day.png");
        compare(item.config.requestedSettings.default.darkPath, "/tmp/missing-night.jpg");
    }
    function test_pairOverrideKeepsDefaultAndDisconnectedChoices() {
        const item = host();
        saved(item, {
            enabled: false,
            default: {
                path: "/tmp/single.png",
                fit: "cover",
                mode: "appearance",
                lightPath: "/tmp/day.png",
                darkPath: "/tmp/night.jpg"
            },
            outputs: {
                "DP-9": {
                    path: "/tmp/offline.png",
                    fit: "tile",
                    mode: "appearance",
                    lightPath: "/tmp/offline-day.png",
                    darkPath: "/tmp/offline-night.jpg"
                }
            }
        });
        item.page.selectMonitor("DP-1");
        item.page.setOverride(true);
        item.page.choosePath("/tmp/own-night.jpg", "darkPath");
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
        compare(item.page.draft.outputs["DP-1"].lightPath, "/tmp/day.png");
        compare(item.page.draft.outputs["DP-1"].darkPath, "/tmp/own-night.jpg");
        compare(item.page.draft.outputs["DP-9"].darkPath, "/tmp/offline-night.jpg");
        item.page.selectMonitor("DP-9");
        compare(item.page.selectedDisplay.connected, false);
        item.page.setMode(0);
        compare(item.page.selectedAssignment.path, "/tmp/offline.png");
        compare(item.page.selectedAssignment.darkPath, "/tmp/offline-night.jpg");
        item.page.setOverride(false);
        compare(item.page.draft.outputs["DP-1"].darkPath, "/tmp/own-night.jpg");
        compare(item.config.wallpaperSettings.outputs["DP-9"].darkPath, "/tmp/offline-night.jpg");
    }
    function test_resetClearsPairAndRetainedSingleChoices() {
        const item = host();
        item.page.choosePath("/tmp/single.png");
        pair(item);
        item.page.selectMonitor("DP-1");
        item.page.setOverride(true);
        item.page.reset();
        tryCompare(item.page, "saving", false);
        compare(item.config.resetCount, 1);
        compare(item.page.draft.default.mode, "static");
        compare(item.page.draft.default.path, "");
        compare(item.page.draft.default.lightPath, "");
        compare(item.page.draft.default.darkPath, "");
        compare(Object.keys(item.page.draft.outputs).length, 0);
    }
    function test_missingAppearanceAuthorityCannotEnablePairsButCanDisable() {
        const item = host();
        item.page.choosePath("/tmp/single.png");
        pair(item);
        item.page.setManagement(true);
        item.config.effectiveAppearanceSupported = false;
        compare(item.page.draftValid, false);
        compare(item.page.effectiveAppearanceMode, "");
        compare(findChild(item, "wallpaperModeSelector").enabled, true);
        item.page.save();
        compare(item.config.saveCount, 0);
        item.page.setManagement(false);
        compare(item.page.draftValid, true);
        item.page.setMode(0);
        compare(item.page.draft.default.mode, "static");
        compare(item.page.draft.default.lightPath, "/tmp/day.png");
        compare(item.page.draft.default.darkPath, "/tmp/night.jpg");
        compare(item.page.saveEnabled, true);
        compare(findChild(item, "wallpaperModeSelector").enabled, true);
        compare(item.page.modeIds, ["static", "rotation"]);
        item.page.setMode(1);
        compare(item.page.draft.default.mode, "static");
    }
    function test_lostAppearanceAuthorityDuringPairSaveCancelsValidation() {
        const item = host();
        pair(item);
        item.page.setManagement(true);
        item.page.save();
        const request = item.runtime.requests[item.runtime.requests.length - 1];
        item.config.effectiveAppearanceSupported = false;
        compare(item.page.validationPurpose, "");
        item.runtime.validationFinished(request.token, request.path, true, "");
        compare(item.config.saveCount, 0);
        verify(item.page.localError.includes("appearance"));
        compare(item.page.draftDirty, true);
    }
    function test_previewReservesBezelOutsideExactDisplayAspect() {
        const item = host();
        const body = findChild(item.page, "wallpaperPreviewBody");
        verify(body !== null);
        verify(Math.abs(body.width / body.height - 1920 / 1080) < 0.001);
        compare(body.x, 6);
        compare(body.y, 6);
        item.page.selectMonitor("HDMI-A-1");
        wait(0);
        verify(Math.abs(body.width / body.height - 1080 / 1920) < 0.001);
        compare(body.parent.width - body.width, 12);
        compare(body.parent.height - body.height, 12);
    }
    function test_emptyOverrideAndTooManyOverridesCannotSave() {
        const item = host();
        item.page.selectMonitor("DP-1");
        item.page.setOverride(true);
        compare(item.page.draftValid, false);
        compare(item.page.saveEnabled, false);
        verify(item.page.draftIssue.includes("DP-1"));
        item.page.setOverride(false);
        const changed = item.page.copy(item.page.draft);
        for (let index = 0; index < 33; ++index)
            changed.outputs["DP-" + index] = {
                path: "/tmp/image.png",
                fit: "cover"
            };
        item.page.edit(changed);
        compare(item.page.draftValid, false);
        compare(item.page.saveEnabled, false);
        verify(item.page.draftIssue.includes("32"));
    }
    function test_olderConfigServiceIsReadOnly() {
        const item = host();
        item.config.wallpaperSupported = false;
        compare(item.page.configAvailable, false);
        item.page.choosePath("/tmp/image.png");
        item.page.setManagement(true);
        item.page.save();
        item.page.reset();
        compare(item.config.saveCount, 0);
        compare(item.runtime.requests.length, 0);
    }
    function test_newErrorRevealsAlertAndPlainDraftPreservesScroll() {
        const item = host();
        item.height = 480;
        item.page.choosePath("/tmp/image.png");
        const scroll = findChild(item, "wallpaperScrollView");
        wait(20);
        const flick = scroll.contentItem;
        flick.contentY = flick.contentHeight - flick.height;
        wait(0);
        verify(flick.contentY > 0);
        item.page.setFit(1);
        wait(0);
        verify(flick.contentY > 0);
        item.page.localError = "The image could not be checked.";
        tryCompare(flick, "contentY", 0);
    }
    function test_selectionIsDraftOnlyAndValidatesPreview() {
        const item = host();
        const path = "/tmp/海岸, blue #1%.png";
        item.page.choosePath(path);
        compare(item.page.draft.default.path, path);
        compare(item.config.wallpaperSettings.default.path, "");
        compare(item.config.saveCount, 0);
        compare(item.runtime.retryCount, 0);
        compare(item.page.validatedPreviewPath, "");
        item.runtime.completeLast();
        compare(item.page.validatedPreviewPath, path);
        compare(item.page.validationPurpose, "");
    }
    function test_invalidImageDoesNotSaveOrPreview() {
        const item = host();
        item.page.choosePath("/tmp/corrupt.png");
        item.runtime.completeLast(false, "Image could not be decoded.");
        compare(item.page.previewError, "Image could not be decoded.");
        compare(item.page.validatedPreviewPath, "");
        item.page.setManagement(true);
        item.page.save();
        item.runtime.completeLast(false, "Image could not be decoded.");
        compare(item.page.localError, "Image could not be decoded.");
        compare(item.config.saveCount, 0);
        compare(item.page.draftDirty, true);
        compare(item.page.controlsEnabled, true);
    }
    function test_saveChecksEveryDistinctImageThenPersistsWithoutRuntimeActivation() {
        const item = host();
        item.page.choosePath("/tmp/default.png");
        item.page.selectMonitor("DP-1");
        item.page.setOverride(true);
        item.page.choosePath("/tmp/output.jpg");
        item.page.setFit(1);
        item.page.setManagement(true);
        item.page.save();
        compare(item.page.validationPurpose, "save");
        compare(item.runtime.requests[item.runtime.requests.length - 1].path, "/tmp/default.png");
        item.runtime.completeLast();
        compare(item.config.saveCount, 0);
        compare(item.runtime.requests[item.runtime.requests.length - 1].path, "/tmp/output.jpg");
        item.runtime.completeLast();
        tryCompare(item.config, "saveCount", 1);
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.requestedRevision, "9");
        compare(item.config.wallpaperSettings.outputs["DP-1"].fit, "contain");
        compare(item.runtime.retryCount, 0);
        compare(item.runtime.available, false);
        verify(item.page.saveNotice.length > 0);
    }
    function test_disableRetainsMissingImagesAndDoesNotRequireDecode() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/gone.png",
                fit: "contain"
            },
            outputs: {
                "DP-9": {
                    path: "/tmp/also-gone.jpg",
                    fit: "tile"
                }
            }
        });
        item.page.setManagement(false);
        const count = item.runtime.requests.length;
        item.page.save();
        compare(item.runtime.requests.length, count);
        tryCompare(item.page, "draftDirty", false);
        compare(item.config.wallpaperSettings.enabled, false);
        compare(item.config.wallpaperSettings.outputs["DP-9"].path, "/tmp/also-gone.jpg");
    }
    function test_disconnectedOverrideRetainedAndInheritRemovesOnlyChosenOverride() {
        const item = host();
        saved(item, {
            enabled: false,
            default: {
                path: "/tmp/default.png",
                fit: "cover"
            },
            outputs: {
                "DP-9": {
                    path: "/tmp/offline.png",
                    fit: "tile"
                },
                "DP-1": {
                    path: "/tmp/one.jpg",
                    fit: "contain"
                }
            }
        });
        compare(item.page.displayChoices.length, 4);
        compare(item.page.displayChoices[3].connected, false);
        item.page.selectMonitor("DP-9");
        compare(item.page.selectedAssignment.path, "/tmp/offline.png");
        item.page.setOverride(false);
        compare(item.page.selectedAssignment.path, "/tmp/default.png");
        compare(item.page.selectedMonitor, "");
        compare(item.page.assignmentEditable, true);
        compare(item.page.draft.outputs["DP-1"].path, "/tmp/one.jpg");
        verify(!Object.prototype.hasOwnProperty.call(item.page.draft.outputs, "DP-9"));
        compare(item.config.wallpaperSettings.outputs["DP-9"].path, "/tmp/offline.png");
    }
    function test_externalRevisionPreservesDraftAndRejectsStaleValidation() {
        const item = host();
        item.page.choosePath("/tmp/new.png");
        item.page.setManagement(true);
        item.page.save();
        const request = item.runtime.requests[item.runtime.requests.length - 1];
        item.config.revisionToken = "10";
        wait(0);
        compare(item.page.externalChangeWhileEditing, true);
        compare(item.page.draft.default.path, "/tmp/new.png");
        compare(item.page.saveEnabled, false);
        item.runtime.validationFinished(request.token, request.path, true, "");
        compare(item.config.saveCount, 0);
        item.page.loadCurrent();
        compare(item.page.externalChangeWhileEditing, false);
        compare(item.page.draft.default.path, "");
        compare(item.page.draftRevision, "10");
    }
    function test_latestPreviewWins() {
        const item = host();
        item.page.choosePath("/tmp/old.png");
        const oldRequest = item.runtime.requests[item.runtime.requests.length - 1];
        item.page.choosePath("/tmp/new.png");
        item.runtime.completeLast();
        item.runtime.validationFinished(oldRequest.token, oldRequest.path, true, "");
        compare(item.page.validatedPreviewPath, "/tmp/new.png");
    }
    function test_failedSaveKeepsDraftAndExposesRetry() {
        const item = host();
        item.config.failSave = true;
        item.page.choosePath("/tmp/new.png");
        item.page.save();
        item.runtime.completeLast();
        tryCompare(item.page, "saving", false);
        compare(item.page.draftDirty, true);
        compare(item.page.localError, "Cannot persist wallpaper preferences.");
        compare(item.page.saveEnabled, true);
        compare(item.config.wallpaperSettings.default.path, "");
    }
    function test_resetCancelThenExplicitReset() {
        const item = host();
        saved(item, {
            enabled: true,
            default: {
                path: "/tmp/image.png",
                fit: "tile"
            },
            outputs: {}
        });
        const dialog = findChild(item, "wallpaperResetDialog");
        verify(dialog !== null);
        dialog.open();
        tryCompare(dialog, "opened", true);
        dialog.reject();
        tryCompare(dialog, "visible", false);
        compare(item.config.resetCount, 0);
        compare(item.config.wallpaperSettings.enabled, true);
        dialog.open();
        tryCompare(dialog, "opened", true);
        const confirm = findChild(item.page, "wallpaperConfirmResetButton");
        verify(confirm !== null);
        // Popup.opened can precede the footer's layout polish under Basic.
        // Deliver the real click only after its final geometry is rendered.
        verify(waitForPolish(item, 1000));
        verify(waitForRendering(confirm));
        verify(confirm.enabled);
        verify(confirm.width > 0 && confirm.height >= 44);
        mouseClick(confirm, confirm.width / 2, confirm.height / 2);
        tryCompare(item.config, "busy", false);
        tryCompare(item.page, "draftDirty", false);
        tryCompare(item.config, "resetCount", 1);
        compare(item.config.wallpaperSettings.enabled, false);
        compare(item.config.wallpaperSettings.default.path, "");
    }
    function test_runtimeStatesAreIndependentOfSavedDraft_data() {
        return ["off", "starting", "ready", "applying", "partial", "missing-image", "external-owner", "failed", "unavailable"].map(value => ({
                    tag: value,
                    status: value
                }));
    }
    function test_runtimeStatesAreIndependentOfSavedDraft(data) {
        const item = host();
        item.runtime.available = true;
        item.runtime.status = data.status;
        compare(item.page.currentRuntimeStatus, data.status);
        verify(item.page.runtimeTitle.length > 0);
        compare(item.page.draftDirty, false);
        compare(item.config.saveCount, 0);
        item.page.choosePath("/tmp/draft.png");
        const retry = findChild(item, "wallpaperRetryButton");
        compare(retry.enabled, false);
    }
    function test_compactDarkLightRtlGeometry_data() {
        return [
            {
                tag: "dark-ltr",
                theme: "dark",
                direction: Qt.LeftToRight
            },
            {
                tag: "light-ltr",
                theme: "light",
                direction: Qt.LeftToRight
            },
            {
                tag: "dark-rtl",
                theme: "dark",
                direction: Qt.RightToLeft
            },
            {
                tag: "light-rtl",
                theme: "light",
                direction: Qt.RightToLeft
            }
        ];
    }
    function test_compactDarkLightRtlGeometry(data) {
        ShellTheme.previewMode = data.theme;
        const item = host();
        item.width = 423;
        item.height = 480;
        item.page.layoutDirection = data.direction;
        item.page.choosePath("/tmp/very long path with spaces/海岸, image.png");
        wait(30);
        const scroll = findChild(item, "wallpaperScrollView");
        verify(scroll.contentWidth <= scroll.width);
        const flick = scroll.contentItem;
        verify(flick.contentHeight > flick.height);
        flick.contentY = flick.contentHeight - flick.height;
        wait(20);
        const save = findChild(item, "wallpaperSaveButton");
        const reset = findChild(item, "wallpaperResetButton");
        verify(save.height >= 44);
        verify(reset.height >= 44);
        const position = reset.mapToItem(item.page, 0, 0);
        verify(position.x >= 0 && position.x + reset.width <= item.width);
        verify(position.y >= 0 && position.y + reset.height <= item.height);
        mouseClick(save);
        compare(item.page.validationPurpose, "save");
    }
    function test_pairCardsResponsiveAndRtl_data() {
        const rows = [];
        for (const width of [423, 850]) {
            for (const direction of [Qt.LeftToRight, Qt.RightToLeft])
                rows.push({
                    tag: width + "-" + direction,
                    width: width,
                    direction: direction
                });
        }
        return rows;
    }
    function test_pairCardsResponsiveAndRtl(data) {
        const item = host();
        item.width = data.width;
        item.height = 480;
        item.page.layoutDirection = data.direction;
        pair(item, "/tmp/a very long image filename/海岸, light.png", "/tmp/a very long image filename/海岸, dark.jpg");
        wait(30);
        const grid = findChild(item, "wallpaperAppearanceGrid");
        const light = findChild(item, "wallpaperLightCard");
        const dark = findChild(item, "wallpaperDarkCard");
        const scroll = findChild(item, "wallpaperScrollView");
        compare(grid.columns, data.width < 680 ? 1 : 2);
        verify(scroll.contentWidth <= scroll.width);
        for (const card of [light, dark]) {
            const position = card.mapToItem(item.page, 0, 0);
            verify(position.x >= 0 && position.x + card.width <= item.width);
        }
        if (data.width < 680)
            verify(dark.y >= light.y + light.height);
        else if (data.direction === Qt.RightToLeft)
            verify(light.x >= dark.x + dark.width);
        else
            verify(dark.x >= light.x + light.width);
        const button = findChild(item, "wallpaperChooseDarkButton");
        const flick = scroll.contentItem;
        flick.contentY = button.mapToItem(flick.contentItem, 0, 0).y - 150;
        wait(30);
        verify(button.height >= 44);
        mouseClick(button);
        compare(item.page.pickerField, "darkPath");
        compare(item.config.saveCount, 0);
    }
}
