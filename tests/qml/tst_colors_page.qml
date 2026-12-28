pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import HyprShelld.Client as NativeClient
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "ColorsPage"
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
            property alias picker: screenPicker
            Rectangle { anchors.fill: parent; color: ShellTheme.canvas }
            QtObject {
                id: config
                property bool available: true
                property bool colorsSupported: true
                property bool busy: false
                property string revisionToken: "9"
                property string lastErrorMessage: ""
                property string lastErrorOperation: ""
                property var recentColors: []
                property var wallpaperSettings: ({default: {path: "/missing/a.png"}, outputs: {}})
                property var colorsSettings: ({source: "preset", preset: "hsd", custom: {light: "#007d84", dark: "#40e1d1"}, wallpaper: {source: "default", connector: "", lightPath: "", darkPath: ""}, overrides: {light: {}, dark: {}}})
                property int saves: 0
                property int resets: 0
                property int recentWrites: 0
                property string requestedRevision: ""
                property bool failSave: false
                signal colorsMutationFinished(bool success, string revisionToken)
                function setColors(value, revision) {
                    ++saves;
                    requestedRevision = revision;
                    busy = true;
                    Qt.callLater(() => {
                        if (failSave) {
                            lastErrorOperation = "colors";
                            lastErrorMessage = "Cannot save colors.";
                        } else {
                            colorsSettings = JSON.parse(JSON.stringify(value));
                            revisionToken = String(Number(revisionToken) + 1);
                        }
                        busy = false;
                        colorsMutationFinished(!failSave, revisionToken);
                    });
                }
                function resetColors(revision) { ++resets; setColors(page.defaults(), revision); }
                function recordRecentColor(value, revision) {
                    ++recentWrites;
                    requestedRevision = revision;
                    recentColors = [value];
                    revisionToken = String(Number(revisionToken) + 1);
                }
                function rememberColor(value) { recordRecentColor(value, revisionToken); }
            }
            QtObject {
                id: runtime
                property bool available: true
                property string status: "ready"
                property string errorMessage: ""
                property bool previewBusy: false
                property var previewResult: ({})
                property var sources: ({})
                property int previews: 0
                property int cancels: 0
                property int retries: 0
                property string clipboardText: "untouched"
                function requestPreview(value) { ++previews; previewBusy = true; }
                function cancelPreview() { ++cancels; previewBusy = false; }
                function retry() { ++retries; }
                property bool copyAvailable: true
                function copyText(value) { if (!copyAvailable) return false; clipboardText = value; return true; }
                function localFilePath(value) { return ""; }
            }
            QtObject {
                id: screenPicker
                property bool busy: false
                property string errorMessage: ""
                property int starts: 0
                signal picked(color value)
                signal cancelled()
                signal failed()
                function start() { ++starts; busy = true; }
                function cancel() { busy = false; cancelled(); }
            }
            Settings.ColorsPage {
                id: page
                anchors.fill: parent
                configuration: config
                runtime: runtime
                screenPicker: screenPicker
                active: true
            }
        }
    }

    function createHost() {
        const host = createTemporaryObject(hostComponent, testCase);
        verify(host);
        tryCompare(host.page, "initialized", true);
        return host;
    }
    function init() { failOnWarning(/.*/); }
    function findControl(host, name) {
        const object = findChild(host, name);
        if (object) return object;
        function visit(item) {
            if (!item) return null;
            if (item.objectName === name) return item;
            for (const child of (item.children || [])) {
                const found = visit(child);
                if (found) return found;
            }
            return null;
        }
        return visit(host.contentItem);
    }
    function test_initialDefaultsAndAllRolesExist() {
        const host = createHost();
        compare(host.page.draftDirty, false);
        compare(host.page.saveEnabled, false);
        compare(host.page.draftIssue, "");
        compare(host.page.previewPalettes.light.primary, ColorPalette.defaultPalettes.light.primary);
        for (const role of ColorPalette.roles)
            tryVerify(() => !!findControl(host, "colorsRole_" + role.id), 1000, role.id);
        compare(host.runtime.previews, 0);
    }
    function test_saveAndDiscardDoNotWriteOnEdit() {
        const host = createHost();
        host.page.selectPreset("purple");
        compare(host.page.draftDirty, true);
        compare(host.config.saves, 0);
        host.page.discard();
        compare(host.page.draft.preset, "hsd");
        host.page.selectPreset("green");
        host.page.save();
        tryCompare(host.page, "saving", false);
        compare(host.config.colorsSettings.preset, "green");
        compare(host.page.draftDirty, false);
        compare(host.config.requestedRevision, "9");
    }
    function checkCaptions(host, lightPending, darkPending) {
        for (const [mode, pending] of [["light", lightPending], ["dark", darkPending]]) {
            const caption = findControl(host, "colorsPreviewCaption-" + mode);
            verify(caption !== null);
            compare(caption.text, pending ? "Preview only until saved" : "", mode);
            compare(caption.Accessible.ignored, !pending);
            if (pending)
                verify(caption.visible);
        }
    }
    function test_paletteCaptionsFollowConfirmedColors() {
        const host = createHost();
        const page = host.page;
        const lightCard = findControl(host, "colorsPreviewCard-light");
        const darkCard = findControl(host, "colorsPreviewCard-dark");
        host.width = 656;
        checkCaptions(host, false, false);
        const custom = page.copy(page.draft);
        custom.source = "custom";
        custom.custom.light = "#1457bb";
        page.edit(custom);
        compare(host.config.revisionToken, "9");
        checkCaptions(host, true, true);
        compare(host.config.saves, 0);
        page.save();
        tryCompare(page, "saving", false);
        checkCaptions(host, false, false);
        verify(page.saveNotice.length > 0);
        compare(host.config.colorsSettings.custom.light, "#1457bb");
        compare(host.config.revisionToken, "10");

        const updated = page.copy(page.draft);
        updated.custom.light = "#932354";
        page.edit(updated);
        compare(page.saveNotice, "");
        checkCaptions(host, true, false);
        tryVerify(() => lightCard.width > 0 && darkCard.x > lightCard.x);
        verify(Math.abs(lightCard.width - darkCard.width) <= 1);
        compare(lightCard.y, darkCard.y);
        compare(lightCard.height, darkCard.height);
        page.discard();
        checkCaptions(host, false, false);
        compare(page.draft.custom.light, "#1457bb");
        compare(host.config.saves, 1);
        compare(host.config.revisionToken, "10");

        const override = page.copy(page.draft);
        override.overrides.dark.companion = {rgb: "#abcdef", opacity: 1};
        page.edit(override);
        checkCaptions(host, false, true);
        page.clearOverride("companion");
        checkCaptions(host, false, false);
    }
    function test_recentsAndUnrelatedRevisionRebaseOnlyUnchangedColors() {
        const host = createHost();
        host.page.selectPreset("purple");
        host.config.recordRecentColor({rgb: "#123456", opacity: 0.5}, "9");
        tryCompare(host.page, "draftRevision", "10");
        compare(host.page.externalChangeWhileEditing, false);
        compare(host.page.draft.preset, "purple");
        host.config.revisionToken = "9007199254740993";
        tryCompare(host.page, "draftRevision", "9007199254740993");
        compare(host.page.externalChangeWhileEditing, false);
        const changed = host.page.copy(host.config.colorsSettings);
        changed.preset = "orange";
        host.config.colorsSettings = changed;
        host.config.revisionToken = "9007199254740994";
        tryCompare(host.page, "externalChangeWhileEditing", true);
        compare(host.page.draft.preset, "purple");
        compare(host.page.saveEnabled, false);
        host.page.discard();
        compare(host.page.draft.preset, "orange");
        compare(host.page.externalChangeWhileEditing, false);
    }
    function test_offlineImageIntentSavesAndPreservesOtherSources() {
        const host = createHost();
        host.page.selectPreset("pink");
        host.page.selectSource("wallpaper");
        host.page.setWallpaperSource("images");
        compare(host.page.saveEnabled, false);
        host.page.choosePath("light", "/missing/day.png");
        host.page.choosePath("dark", "/missing/night.jpg");
        compare(host.page.draftIssue, "");
        compare(host.page.saveEnabled, true);
        host.runtime.available = false;
        host.page.save();
        tryCompare(host.page, "saving", false);
        checkCaptions(host, false, false);
        host.page.choosePath("dark", "/missing/other.jpg");
        checkCaptions(host, false, true);
        host.page.discard();
        checkCaptions(host, false, false);
        compare(host.config.colorsSettings.wallpaper.darkPath, "/missing/night.jpg");
        compare(host.config.colorsSettings.preset, "pink");
        host.page.selectSource("custom");
        compare(host.page.draft.wallpaper.lightPath, "/missing/day.png");
    }
    function test_saveFailureAndServiceLossRetainDraft() {
        const host = createHost();
        host.page.selectPreset("purple");
        host.config.failSave = true;
        host.page.save();
        tryCompare(host.page, "saving", false);
        compare(host.page.draft.preset, "purple");
        compare(host.page.draftDirty, true);
        verify(host.page.localError.length > 0);
        compare(host.page.saveNotice, "");
        checkCaptions(host, true, true);
        host.config.available = false;
        compare(host.page.saveEnabled, false);
        compare(host.page.draft.preset, "purple");
        host.config.available = true;
        tryCompare(host.page, "controlsEnabled", true);
    }
    function test_attentionStatusIsRevealed_data() {
        return [{tag: "save-failure", state: "failure"},
            {tag: "external-conflict", state: "conflict"},
            {tag: "configuration-loss", state: "unavailable"}];
    }
    function test_attentionStatusIsRevealed(data) {
        const host = createHost();
        host.width = 423;
        host.height = 480;
        host.page.selectPreset("purple");
        const scroll = findChild(host, "colorsOptionsScrollView").contentItem;
        wait(50);
        scroll.contentY = scroll.contentHeight - scroll.height;
        const loadSaved = findChild(host, "colorsLoadSavedButton");
        const card = findChild(host, "colorsStatusCard");
        verify(card.mapToItem(scroll, 0, 0).y < 0);
        if (data.state === "failure") {
            host.config.failSave = true;
            host.page.save();
            tryVerify(() => host.page.localError.length > 0);
        } else if (data.state === "conflict") {
            const changed = host.page.copy(host.config.colorsSettings);
            changed.preset = "orange";
            host.config.colorsSettings = changed;
            host.config.revisionToken = "10";
            tryCompare(host.page, "externalChangeWhileEditing", true);
        } else {
            host.config.available = false;
        }
        tryVerify(() => card.mapToItem(scroll, 0, 0).y >= 0
            && card.mapToItem(scroll, 0, 0).y + card.height <= scroll.height);
        if (data.state === "conflict")
            verify(loadSaved.enabled && loadSaved.visible);
        compare(host.page.draft.preset, "purple");
    }
    function test_statusRevealDoesNotMoveOrdinaryOrInactiveWork() {
        const host = createHost();
        const scroll = findChild(host, "colorsOptionsScrollView").contentItem;
        wait(50);
        scroll.contentY = 800;
        host.page.selectPreset("purple");
        wait(50);
        compare(scroll.contentY, 800);
        host.page.save();
        tryCompare(host.page, "saving", false);
        wait(50);
        compare(scroll.contentY, 800);
        host.page.localError = "Temporary error";
        host.page.localError = "";
        wait(50);
        compare(scroll.contentY, 800);
        host.page.localError = "A failure while navigating away";
        host.page.active = false;
        wait(50);
        compare(scroll.contentY, 800);
        host.page.localError = "";
        host.config.lastErrorOperation = "recent-colors";
        host.config.lastErrorMessage = "Recent colors could not be saved";
        compare(findChild(host, "colorsStatusText").color, ShellTheme.warning);
        host.config.lastErrorMessage = "";
        host.config.available = false;
        compare(findChild(host, "colorsStatusText").color, ShellTheme.warning);
    }
    Component {
        id: nativeNotifyComponent
        QtObject {
            id: observer
            property int busyNotifications: 0
            property int resultNotifications: 0
            property Connections connection: Connections {
                target: NativeClient.ColorClient
                function onPreviewBusyChanged() { ++observer.busyNotifications; }
                function onPreviewResultChanged() { ++observer.resultNotifications; }
            }
        }
    }
    function test_nativePreviewPropertyNotifications() {
        const observer = createTemporaryObject(nativeNotifyComponent, testCase);
        verify(observer);
        // The native client shares previewChanged as both properties' NOTIFY
        // signal. Qt must deliver the property handlers used by the page too.
        NativeClient.ColorClient.cancelPreview();
        compare(observer.busyNotifications, 1);
        compare(observer.resultNotifications, 1);
    }
    function test_pickerSampleCancelAndAcceptAreDraftOnly() {
        const host = createHost();
        host.page.openColor("dark", "outline", false);
        const picker = findChild(host, "colorPicker");
        verify(picker);
        tryCompare(picker, "opened", true);
        picker.applySample("#80112233");
        compare(host.config.saves, 0);
        compare(host.config.recentWrites, 0);
        compare(host.runtime.clipboardText, "untouched");
        picker.reject();
        tryCompare(picker, "visible", false);
        compare(host.page.draftDirty, false);
        host.page.openColor("dark", "outline", false);
        picker.applySample("#80112233");
        picker.accept();
        compare(host.page.draftDirty, true);
        checkCaptions(host, false, true);
        compare(host.page.draft.overrides.dark.outline.rgb, "#112233");
        verify(Math.abs(host.page.draft.overrides.dark.outline.opacity - 128 / 255) < 0.001);
        compare(host.config.recentWrites, 1);
        compare(host.config.saves, 0);
        compare(host.runtime.clipboardText, "untouched");
    }
    function test_copyIsExplicitAndDoesNotAcceptPicker() {
        const host = createHost();
        host.page.openColor("light", "companion", false);
        const picker = findChild(host, "colorPicker");
        picker.applySample("#123456");
        picker.copyCurrent("hex");
        compare(host.runtime.clipboardText.toLowerCase(), "#123456");
        compare(host.config.recentWrites, 1);
        compare(host.page.draftDirty, false);
        picker.reject();
    }
    function test_acceptWhileRecentWriteIsBusyKeepsLocalColor() {
        const host = createHost();
        host.page.openColor("light", "companion", false);
        const picker = findChild(host, "colorPicker");
        picker.applySample("#123456");
        picker.copyCurrent("hex");
        host.config.busy = true;
        picker.accept();
        compare(host.page.draft.overrides.light.companion.rgb, "#123456");
        compare(host.config.saves, 0);
        compare(host.config.recentWrites, 2);
    }
    function test_failedCopyDoesNotRecordOrCommit() {
        const host = createHost();
        host.runtime.copyAvailable = false;
        host.page.openColor("light", "companion", false);
        const picker = findChild(host, "colorPicker");
        picker.applySample("#123456");
        picker.copyCurrent("hex");
        compare(host.runtime.clipboardText, "untouched");
        compare(host.config.recentWrites, 0);
        compare(host.page.draftDirty, false);
        verify(picker.errorMessage.length > 0);
        picker.reject();
    }
    function test_overridesResetIndependentlyAndWholeResetPreservesRecents() {
        const host = createHost();
        const changed = host.page.copy(host.page.draft);
        changed.overrides.light.companion = {rgb: "#123456", opacity: 1};
        changed.overrides.dark.outline = {rgb: "#abcdef", opacity: 0.5};
        host.page.edit(changed);
        host.page.editorMode = "dark";
        host.page.resetMode();
        compare(Object.keys(host.page.draft.overrides.dark).length, 0);
        compare(host.page.draft.overrides.light.companion.rgb, "#123456");
        host.page.editorMode = "light";
        host.page.clearOverride("companion");
        compare(host.page.draftDirty, false);
        host.config.recentColors = [{rgb: "#123456", opacity: 1}];
        host.page.selectPreset("orange");
        host.page.save();
        tryCompare(host.page, "saving", false);
        host.page.resetAll();
        tryCompare(host.page, "saving", false);
        compare(host.config.resets, 1);
        compare(host.page.draft.preset, "hsd");
        compare(host.config.recentColors.length, 1);
    }
    function test_samePathSourceChangesRefreshAndPreviewCannotWrite() {
        const host = createHost();
        host.page.selectSource("wallpaper");
        tryVerify(() => host.runtime.previews > 0);
        const count = host.runtime.previews;
        host.runtime.sources = {light: {sha256: "new"}};
        tryVerify(() => host.runtime.previews > count);
        host.runtime.previewResult = {sources: {}, error: "Image unavailable"};
        host.runtime.previewBusy = false;
        tryCompare(host.page, "previewError", "Image unavailable");
        compare(host.config.saves, 0);
        compare(host.config.colorsSettings.source, "preset");
        host.page.active = false;
        compare(host.page.requestedPreviewKey, "");
    }
    function test_compactRtlRemainsScrollable_data() {
        return [{tag: "ltr", direction: Qt.LeftToRight}, {tag: "rtl", direction: Qt.RightToLeft}];
    }
    function test_compactRtlRemainsScrollable(data) {
        const host = createHost();
        host.width = 423;
        host.height = 480;
        host.page.layoutDirection = data.direction;
        wait(100);
        const scroll = findChild(host, "colorsOptionsScrollView");
        verify(scroll);
        verify(scroll.contentItem.contentWidth <= host.width + 1);
        const save = findChild(host, "colorsSaveButton");
        verify(save);
        verify(save.height >= 44);
        compare(host.page.layoutDirection, data.direction);
    }
    function test_compactCustomAndWallpaperSources_data() {
        return [{tag: "ltr", direction: Qt.LeftToRight}, {tag: "rtl", direction: Qt.RightToLeft}];
    }
    function test_compactCustomAndWallpaperSources(data) {
        const host = createHost();
        host.width = 423;
        host.height = 700;
        host.page.layoutDirection = data.direction;
        host.page.selectSource("custom");
        wait(50);
        const light = findControl(host, "colorsSeed_light");
        const dark = findControl(host, "colorsSeed_dark");
        verify(light && dark);
        verify(light.width <= host.width - 36);
        verify(dark.mapToItem(host.contentItem, 0, 0).y >= light.mapToItem(host.contentItem, 0, 0).y + light.height);
        const prefix = "/tmp/hyprshelld-colors-sources-" + Date.now() + "-" + data.tag;
        capture(host.contentItem, prefix + "-custom.png");
        host.page.selectSource("wallpaper");
        host.page.setWallpaperSource("images");
        host.page.choosePath("light", "/missing/Example color source folder/a detailed wallpaper photograph.png");
        host.page.choosePath("dark", "/missing/Example color source folder/a detailed nighttime photograph.jpeg");
        wait(50);
        const chooseLight = findControl(host, "colorsChoose_light");
        const chooseDark = findControl(host, "colorsChoose_dark");
        verify(chooseLight && chooseDark);
        verify(chooseLight.width <= host.width - 36);
        verify(chooseDark.width <= host.width - 36);
        capture(host.contentItem, prefix + "-images.png");
        console.log("COLORS_SOURCE_CAPTURE " + prefix);
    }
    function test_visualCapture_data() {
        const rows = [];
        for (const mode of ["light", "dark"])
            for (const direction of [Qt.LeftToRight, Qt.RightToLeft])
                for (const compact of [false, true])
                    rows.push({tag: mode + "-" + (direction === Qt.RightToLeft ? "rtl" : "ltr") + "-" + (compact ? "compact" : "wide"), mode: mode, direction: direction, compact: compact});
        return rows;
    }
    function capture(item, path) {
        wait(30);
        let complete = false;
        let success = false;
        item.grabToImage(result => { success = result.saveToFile(path); complete = true; });
        tryVerify(() => complete, 3000);
        verify(success, path);
    }
    function test_visualCapture(data) {
        const host = createHost();
        ShellTheme.previewMode = data.mode;
        host.width = data.compact ? 423 : 850;
        host.height = data.compact ? 480 : 900;
        host.page.layoutDirection = data.direction;
        wait(50);
        const prefix = "/tmp/hyprshelld-colors-" + Date.now() + "-" + data.tag;
        capture(host.contentItem, prefix + "-source.png");
        const scroll = findChild(host, "colorsOptionsScrollView").contentItem;
        const role = findControl(host, "colorsRole_primary");
        verify(role);
        scroll.contentY = Math.max(0, role.mapToItem(scroll.contentItem, 0, 0).y - 70);
        capture(host.contentItem, prefix + "-roles.png");
        scroll.contentY = Math.max(0, scroll.contentHeight - scroll.height);
        capture(host.contentItem, prefix + "-actions.png");
        console.log("COLORS_CAPTURE " + prefix);
        ShellTheme.previewMode = "";
    }
}
