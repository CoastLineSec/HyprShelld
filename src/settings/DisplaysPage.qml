pragma ComponentBehavior: Bound

import QtQuick
import QtCore as Core
import "DisplayGeometry.js" as Geometry
import "DisplaySnapping.js" as Snapping
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root
    property var desktop: null
    readonly property var previewOutputs: displayPreview.layout.entries
    readonly property alias navigationViewport: displayScroll.contentItem

    property var backlight: null

    function revealBrightness() {
        displayScroll.revealTarget(brightnessSection);
    }

    property bool serviceAvailable: false
    property string unavailableReason: ""
    property bool discoveryUnavailable: false
    property bool writable: false
    property bool busy: false
    property bool sharedMutationBusy: false
    property bool sharedApplySafe: false
    property var snapshot: ({})
    property var connectedDisplays: []
    // Qt exposes QVariantList as a sequence, including each output's modes.
    // Make a plain JS snapshot before the array checks and draft selection.
    readonly property var displayInventory: root.clone(root.connectedDisplays) || []
    property string topologyDigest: ""
    property double observedAtMs: 0
    property double revision: 0
    property string revisionToken: ""
    property double appliedRevision: 0
    property string loadState: "unavailable"
    property string managementState: "unmanaged"
    property string applyState: "unavailable"
    property string requiredActivation: "none"
    property string sessionConfigurationState: "unavailable"
    property bool desiredStaged: false
    property string confirmationState: "idle"
    property double confirmationRevision: 0
    property double confirmationDeadlineMs: 0
    property string confirmationGeneration: ""
    property bool confirmationOwned: false
    property string errorName: ""
    property string errorMessage: ""
    property real contentTopMargin: SettingsMetrics.pageTop

    // Snapping is an editor preference. It never enters the compositor draft.
    Core.Settings {
        id: editor
        location: Core.StandardPaths.writableLocation(Core.StandardPaths.AppConfigLocation) + "/display-editor.ini"
        property bool snapDisplays: true
    }

    readonly property string inventoryKey: Geometry.inventoryKey(displayInventory)
    property var history: []
    property var draftOutputs: []
    property var synchronizedOutputs: []
    property var synchronizedMonitorRecords: []
    property var offlineRecords: []
    property string selectedOutputId: ""
    property string synchronizedTopologyDigest: ""
    property bool draftDirty: false
    property bool inventoryChangedWhileEditing: false
    property double countdownNowMs: Date.now()
    property string previousConfirmationState: "idle"

    readonly property real minimumTargetSize: 44

    signal refreshRequested
    signal resolveMissingRequested(string token, bool restoreLastGood)
    signal adoptionRequested
    signal applyRequested
    signal previewRequested(var outputs, int timeoutSeconds)
    signal confirmRequested
    signal revertRequested

    readonly property bool baselineCurrent: root.managementState === "managed" && root.applyState === "current" && root.appliedRevision === root.revision && root.requiredActivation === "none"
    // Discovery is cleared during refresh. The client retains a valid
    // confirmation independently until ownership or the active test changes.
    readonly property bool ownsActiveTest: confirmationState === "awaiting-confirmation" && confirmationOwned
    readonly property bool confirmationActive: root.confirmationState !== "idle" || (root.serviceAvailable && root.managementState === "preview")
    readonly property bool missingConfiguration: root.serviceAvailable && !root.writable && root.loadState === "missing-generation" && root.managementState === "unmanaged"
    // Recovery only prepares saved settings. Visual synchronization and
    // monitor discovery can both be waiting for those settings to be writable.
    readonly property bool canResolveMissing: root.missingConfiguration && !root.busy && !root.confirmationActive && root.revisionToken.length > 0
    readonly property bool adoptionAvailable: root.serviceAvailable && root.writable && root.managementState === "unmanaged"
    readonly property bool adoptionEligible: root.adoptionAvailable && !root.busy && !root.sharedMutationBusy && root.sharedApplySafe && !root.confirmationActive
    readonly property bool controlsEnabled: !root.refreshPending && root.serviceAvailable && root.writable && !root.busy && !root.sharedMutationBusy && root.sharedApplySafe && root.baselineCurrent && !root.confirmationActive && root.displayInventory.length > 0
    readonly property bool anyDraftEnabled: {
        if (!Array.isArray(root.draftOutputs))
            return false;
        for (const output of root.draftOutputs) {
            if (output && output.enabled === true)
                return true;
        }
        return false;
    }
    readonly property string draftValidationMessage: root.validateDraftGraph()
    readonly property bool previewEnabled: root.controlsEnabled && root.draftDirty && root.draftValidationMessage.length === 0 && root.draftOutputs.length === root.displayInventory.length && /^[0-9a-f]{64}$/.test(root.topologyDigest)
    readonly property int confirmationSecondsRemaining: Math.max(0, Math.ceil((root.confirmationDeadlineMs - root.countdownNowMs) / 1000))
    readonly property var selectedOutput: root.outputById(root.selectedOutputId)
    readonly property var selectedObservedOutput: root.observedFor(root.selectedOutput ? root.selectedOutput.selector : "")

    function clone(value) {
        try {
            return JSON.parse(JSON.stringify(value));
        } catch (error) {
            return null;
        }
    }

    function outputsEqual(left, right) {
        if (!Array.isArray(left) || !Array.isArray(right))
            return false;
        try {
            return JSON.stringify(left) === JSON.stringify(right);
        } catch (error) {
            return false;
        }
    }

    function observedFor(selector) {
        if (!Array.isArray(root.displayInventory))
            return null;
        for (const output of root.displayInventory) {
            if (output && output.selector === selector)
                return output;
        }
        return null;
    }

    function outputById(id) {
        if (!Array.isArray(root.draftOutputs))
            return null;
        for (const output of root.draftOutputs) {
            if (output && String(output.id) === id)
                return output;
        }
        return null;
    }

    function staticMonitorSelectorValid(value) {
        if (typeof value !== "string")
            return false;
        if (/^[A-Za-z][A-Za-z0-9_.-]{0,127}$/.test(value))
            return !["current", "left", "right", "up", "down"].includes(value);
        return value.indexOf("desc:") === 0 && value.length >= 6 && value.length <= 261 && root.canonicalStringValid(value.substring(5), 256, false);
    }

    function canonicalStringValid(value, maximumLength, allowEmpty) {
        return typeof value === "string" && (allowEmpty || value.length > 0) && value.length <= maximumLength && value.normalize("NFC") === value && !root.hasDisallowedCharacter(value);
    }

    function hasDisallowedCharacter(value) {
        for (let index = 0; index < value.length; ++index) {
            const code = value.codePointAt(index);
            if (code > 0xffff)
                ++index;
            if (code <= 0x001f || (code >= 0x007f && code <= 0x009f) || code === 0x00ad || (code >= 0x0600 && code <= 0x0605) || code === 0x061c || code === 0x06dd || code === 0x070f || (code >= 0x0890 && code <= 0x0891) || code === 0x08e2 || code === 0x180e || (code >= 0x200b && code <= 0x200f) || (code >= 0x202a && code <= 0x202e) || (code >= 0x2060 && code <= 0x2064) || (code >= 0x2066 && code <= 0x206f) || code === 0xfeff || (code >= 0xfff9 && code <= 0xfffb) || code === 0x110bd || code === 0x110cd || (code >= 0x13430 && code <= 0x1343f) || (code >= 0x1bca0 && code <= 0x1bca3) || (code >= 0x1d173 && code <= 0x1d17a) || code === 0xe0001 || (code >= 0xe0020 && code <= 0xe007f)) {
                return true;
            }
        }
        return false;
    }

    function boundedNumber(value, minimum, maximum) {
        return typeof value === "number" && Number.isFinite(value) && value >= minimum && value <= maximum;
    }

    function boundedInteger(value, minimum, maximum) {
        return Number.isSafeInteger(value) && value >= minimum && value <= maximum;
    }

    function outputValidationMessage(output) {
        const selector = output && typeof output.selector === "string" ? output.selector : qsTr("Unknown display");
        const prefix = qsTr("%1: ").arg(selector);
        if (!output || typeof output !== "object")
            return prefix + qsTr("the monitor record is missing.");
        if (typeof output.id !== "string" || !/^[A-Za-z0-9][A-Za-z0-9._:-]{0,127}$/.test(output.id)) {
            return prefix + qsTr("the stable monitor identity is invalid.");
        }
        if (!root.staticMonitorSelectorValid(output.selector))
            return prefix + qsTr("the output selector is invalid.");
        if (typeof output.enabled !== "boolean")
            return prefix + qsTr("the enabled state is invalid.");
        const automaticModes = ["preferred", "highrr", "highres", "maxwidth"];
        const explicitMode = /^[1-9][0-9]{0,4}x[1-9][0-9]{0,4}(?:@(?:[1-9][0-9]{0,3}(?:\.[0-9]{1,3})?|0\.[0-9]{0,2}[1-9]))?$/;
        if (typeof output.mode !== "string" || (!automaticModes.includes(output.mode) && !explicitMode.test(output.mode))) {
            return prefix + qsTr("choose a supported resolution and refresh rate.");
        }
        const automaticPositions = ["auto", "auto-right", "auto-left", "auto-up", "auto-down", "auto-center-right", "auto-center-left", "auto-center-up", "auto-center-down"];
        const explicitPosition = /^(?:0|[+-]?(?:[1-9][0-9]{0,5}|1000000))x(?:0|[+-]?(?:[1-9][0-9]{0,5}|1000000))$/;
        if (typeof output.position !== "string" || (!automaticPositions.includes(output.position) && !explicitPosition.test(output.position))) {
            return prefix + qsTr("choose a valid automatic or explicit position.");
        }
        if (!(output.scale === "auto" || root.boundedNumber(output.scale, 0.25, 3.4028234663852886e+38))) {
            return prefix + qsTr("enter a display scale of at least 0.25.");
        }
        if (!Array.isArray(output.reserved) || output.reserved.length !== 4 || !output.reserved.every(value => Number.isSafeInteger(value))) {
            return prefix + qsTr("reserved edges must be four whole numbers.");
        }
        if (!root.boundedInteger(output.transform, 0, 7))
            return prefix + qsTr("choose a supported orientation.");
        if (typeof output.mirror !== "string" || (output.mirror.length > 0 && !root.staticMonitorSelectorValid(output.mirror))) {
            return prefix + qsTr("choose a valid mirror target.");
        }
        if (output.bitdepth !== 8 && output.bitdepth !== 10)
            return prefix + qsTr("choose 8-bit or 10-bit output.");
        if (!["auto", "srgb", "wide", "edid", "hdr", "hdredid", "dcip3", "dp3", "adobe"].includes(output.cm)) {
            return prefix + qsTr("choose a supported color-management mode.");
        }
        if (!["default", "auto", "srgb", "gamma22", "gamma22force"].includes(output.sdrEotf)) {
            return prefix + qsTr("choose a supported SDR transfer function.");
        }
        if (!root.boundedNumber(output.sdrBrightness, 0, 10))
            return prefix + qsTr("SDR brightness must be from 0 through 10.");
        if (!root.boundedNumber(output.sdrSaturation, 0, 10))
            return prefix + qsTr("SDR saturation must be from 0 through 10.");
        if (!root.boundedInteger(output.vrr, -1, 3))
            return prefix + qsTr("choose a supported variable-refresh mode.");
        if (!root.canonicalStringValid(output.icc, 256, true)) {
            return prefix + qsTr("the ICC profile path is invalid.");
        }
        if (!root.boundedInteger(output.supportsWideColor, -1, 1) || !root.boundedInteger(output.supportsHdr, -1, 1)) {
            return prefix + qsTr("wide-color and HDR support must be automatic, unsupported, or supported.");
        }
        if (!root.boundedNumber(output.sdrMinLuminance, 0, 10000))
            return prefix + qsTr("SDR minimum luminance is invalid.");
        if (!root.boundedInteger(output.sdrMaxLuminance, -1, 2147483647)) {
            return prefix + qsTr("SDR maximum luminance is invalid.");
        }
        if (!root.boundedNumber(output.minLuminance, -1, 10000))
            return prefix + qsTr("HDR minimum luminance is invalid.");
        if (!root.boundedInteger(output.maxLuminance, -1, 2147483647) || !root.boundedInteger(output.maxAvgLuminance, -1, 2147483647)) {
            return prefix + qsTr("HDR maximum luminance metadata is invalid.");
        }
        return "";
    }

    function validateDraftGraph() {
        if (!Array.isArray(root.draftOutputs) || root.draftOutputs.length === 0)
            return qsTr("No connected display is available to test.");
        const bySelector = Object.create(null);
        let usableOutput = false;
        for (const output of root.draftOutputs) {
            if (!output || typeof output.selector !== "string" || bySelector[output.selector])
                return qsTr("The display draft contains a duplicate output.");
            const fieldIssue = root.outputValidationMessage(output);
            if (fieldIssue.length > 0)
                return fieldIssue;
            bySelector[output.selector] = output;
            usableOutput = usableOutput || (output.enabled === true && !output.mirror);
        }
        if (!usableOutput)
            return qsTr("Keep at least one enabled display that is not a mirror.");
        for (const output of root.draftOutputs) {
            if (!output || !output.mirror)
                continue;
            const target = bySelector[String(output.mirror)];
            if (String(output.mirror) === String(output.selector))
                return qsTr("A display cannot mirror itself.");
            if (!target)
                return qsTr("%1 mirrors a display that is no longer connected.").arg(output.selector);
            if (target.enabled !== true)
                return qsTr("%1 cannot mirror a disabled display.").arg(output.selector);
            if (target.mirror)
                return qsTr("Mirror chains are not supported. Choose a direct display for %1.").arg(output.selector);
        }
        const screens = root.previewOutputs.filter(Geometry.independent);
        for (const screen of screens) {
            const others = screens.filter(e => e.id !== screen.id);
            const result = Snapping.placement(screen.x, screen.y, screen, others);
            if (result.overlaps)
                return qsTr("Move %1 clear of the other displays before testing.").arg(screen.selector);
            if (result.cornerOnly)
                return qsTr("Align an edge of %1 instead of just a corner.").arg(screen.selector);
        }
        return "";
    }

    function currentMode(observed) {
        if (!observed || !(Number(observed.width) > 0) || !(Number(observed.height) > 0))
            return "preferred";
        const advertisedModes = Array.isArray(observed.modes) ? observed.modes : [];
        for (const mode of advertisedModes) {
            if (mode && Number(mode.width) === Number(observed.width) && Number(mode.height) === Number(observed.height) && Math.abs(Number(mode.refreshRate) - Number(observed.refreshRate)) <= 0.1 && typeof mode.managedMode === "string" && mode.managedMode.length > 0) {
                return mode.managedMode;
            }
        }
        let refresh = Number(observed.refreshRate);
        if (!isFinite(refresh) || refresh <= 0)
            return "%1x%2".arg(observed.width).arg(observed.height);
        let refreshText = refresh.toFixed(3).replace(/0+$/, "").replace(/\.$/, "");
        return "%1x%2@%3".arg(observed.width).arg(observed.height).arg(refreshText);
    }

    function uniqueId(selector, reservedIds) {
        let safe = String(selector || "display").replace(/[^A-Za-z0-9._:-]/g, "-");
        if (safe.length === 0)
            safe = "display";
        let base = ("display-" + safe).slice(0, 118);
        let candidate = base;
        let suffix = 2;
        while (reservedIds[candidate]) {
            candidate = (base.slice(0, 118 - String(suffix).length) + "-" + suffix);
            ++suffix;
        }
        reservedIds[candidate] = true;
        return candidate;
    }

    function defaultRecord(observed, id) {
        const x = observed && isFinite(Number(observed.x)) ? Math.max(-1000000, Math.min(1000000, Math.round(observed.x))) : 0;
        const y = observed && isFinite(Number(observed.y)) ? Math.max(-1000000, Math.min(1000000, Math.round(observed.y))) : 0;
        const scale = observed && Number(observed.scale) >= 0.25 ? Number(observed.scale) : 1;
        const transform = observed && Number.isInteger(Number(observed.transform)) && Number(observed.transform) >= 0 && Number(observed.transform) <= 7 ? Number(observed.transform) : 0;
        const managedColorModes = ["auto", "srgb", "wide", "edid", "hdr", "hdredid", "dcip3", "dp3", "adobe"];
        const observedColorMode = observed ? String(observed.colorManagement || "").toLowerCase() : "";
        const currentFormat = observed ? String(observed.currentFormat || "").toUpperCase() : "";
        function bounded(value, minimum, maximum, fallback) {
            const number = Number(value);
            return isFinite(number) && number >= minimum && number <= maximum ? number : fallback;
        }
        function boundedInteger(value, minimum, maximum, fallback) {
            const number = Number(value);
            return Number.isInteger(number) && number >= minimum && number <= maximum ? number : fallback;
        }
        return {
            id: id,
            selector: String(observed.selector),
            enabled: observed.enabled !== false,
            mode: root.currentMode(observed),
            position: "%1x%2".arg(x).arg(y),
            scale: scale,
            reserved: [0, 0, 0, 0],
            transform: transform,
            mirror: observed && observed.mirrorOf ? String(observed.mirrorOf) : "",
            bitdepth: ["XRGB2101010", "XBGR2101010"].includes(currentFormat) ? 10 : 8,
            cm: managedColorModes.includes(observedColorMode) ? observedColorMode : "auto",
            sdrEotf: "default",
            sdrBrightness: bounded(observed ? observed.sdrBrightness : undefined, 0, 10, 1),
            sdrSaturation: bounded(observed ? observed.sdrSaturation : undefined, 0, 10, 1),
            vrr: -1,
            icc: "",
            supportsWideColor: boundedInteger(observed ? observed.supportsWideColor : undefined, -1, 1, -1),
            supportsHdr: boundedInteger(observed ? observed.supportsHdr : undefined, -1, 1, -1),
            sdrMinLuminance: bounded(observed ? observed.sdrMinLuminance : undefined, 0, 10000, 0.2),
            sdrMaxLuminance: boundedInteger(observed ? observed.sdrMaxLuminance : undefined, -1, 2147483647, 80),
            minLuminance: bounded(observed ? observed.minLuminance : undefined, -1, 10000, -1),
            maxLuminance: boundedInteger(observed ? observed.maxLuminance : undefined, -1, 2147483647, -1),
            maxAvgLuminance: boundedInteger(observed ? observed.maxAvgLuminance : undefined, -1, 2147483647, -1)
        };
    }

    function selectedRecordExisted() {
        const desired = root.snapshot && Array.isArray(root.snapshot.monitors) ? root.snapshot.monitors : [];
        if (!root.selectedOutput)
            return false;
        return desired.some(record => record && record.selector === root.selectedOutput.selector);
    }

    function synchronizeDraft(markInventoryChange) {
        const desired = root.snapshot && Array.isArray(root.snapshot.monitors) ? root.snapshot.monitors : [];
        const observed = Array.isArray(root.displayInventory) ? root.displayInventory : [];
        const previouslyDirty = root.draftDirty;
        const priorSelection = root.selectedOutputId;
        const ids = {};
        for (const record of desired) {
            if (record && record.id)
                ids[String(record.id)] = true;
        }
        const connectedSelectors = {};
        const online = [];
        for (const display of observed) {
            if (!display || typeof display.selector !== "string" || display.selector.length === 0)
                continue;
            connectedSelectors[display.selector] = true;
            let matched = null;
            // Hyprland applies monitor rules in order, so the last exact
            // connector rule is the effective baseline for this output.
            for (let index = desired.length - 1; index >= 0; --index) {
                const record = desired[index];
                if (record && record.selector === display.selector) {
                    matched = root.clone(record);
                    break;
                }
            }
            if (!matched) {
                matched = root.defaultRecord(display, root.uniqueId(display.selector, ids));
            }
            online.push(matched);
        }
        const offline = [];
        for (const record of desired) {
            if (record && !connectedSelectors[String(record.selector)])
                offline.push(root.clone(record));
        }
        displayPreview.cancelDrag();
        root.history = [];
        root.draftOutputs = online;
        root.synchronizedOutputs = root.clone(online);
        root.synchronizedMonitorRecords = root.clone(desired);
        root.offlineRecords = offline;
        root.synchronizedTopologyDigest = root.topologyDigest;
        root.draftDirty = false;
        root.inventoryChangedWhileEditing = markInventoryChange ? root.inventoryChangedWhileEditing || previouslyDirty : false;
        root.selectedOutputId = online.some(output => String(output.id) === priorSelection) ? priorSelection : online.length > 0 ? String(online[0].id) : "";
    }

    function reviewSnapshot() {
        const desired = root.snapshot && Array.isArray(root.snapshot.monitors) ? root.snapshot.monitors : [];
        if (!root.outputsEqual(desired, root.synchronizedMonitorRecords))
            root.synchronizeDraft(false);
    }

    function normalizeMirrorPositions(outputs) {
        const bySelector = {};
        for (const output of outputs) {
            if (output && typeof output.selector === "string")
                bySelector[String(output.selector)] = output;
        }
        for (const output of outputs) {
            if (!output || !output.mirror)
                continue;
            const target = bySelector[String(output.mirror)];
            if (target && typeof target.position === "string")
                output.position = target.position;
        }
        return outputs;
    }

    function edit(outputs) {
        if (root.outputsEqual(outputs, root.draftOutputs))
            return;
        root.history = root.history.slice(-63).concat([root.clone(root.draftOutputs)]);
        root.showDraft(outputs);
    }

    function showDraft(outputs) {
        root.draftOutputs = outputs;
        root.draftDirty = !root.outputsEqual(outputs, root.synchronizedOutputs);
        root.inventoryChangedWhileEditing = false;
    }

    // Reset only the layout. Retain unrelated color, HDR and advanced edits.
    readonly property var currentLayout: draftOutputs.map(output => {
        const saved = synchronizedOutputs.find(e => e.id === output.id);
        if (!saved)
            return output;
        const reset = root.clone(output);
        for (const field of Geometry.layoutFields)
            reset[field] = saved[field];
        return reset;
    })

    function undo() {
        if (!root.controlsEnabled || !root.history.length)
            return;
        const previous = root.history[root.history.length - 1];
        root.history = root.history.slice(0, -1);
        root.showDraft(previous);
    }

    function replaceOutput(replacement) {
        if (!replacement || !Array.isArray(root.draftOutputs))
            return;
        const outputs = root.clone(root.draftOutputs);
        for (let index = 0; index < outputs.length; ++index) {
            if (String(outputs[index].id) === String(replacement.id)) {
                outputs[index] = root.clone(replacement);
                root.edit(root.normalizeMirrorPositions(outputs));
                return;
            }
        }
    }

    function setOutputPosition(id, x, y) {
        const output = root.outputById(id);
        if (!output || !output.enabled || output.mirror)
            return;
        const replacement = root.clone(output);
        replacement.position = "%1x%2".arg(Math.max(-1000000, Math.min(1000000, Math.round(x)))).arg(Math.max(-1000000, Math.min(1000000, Math.round(y))));
        root.replaceOutput(replacement);
    }

    function resetOutput(id) {
        const output = root.outputById(id);
        const observed = output ? root.observedFor(output.selector) : null;
        if (!output || !observed)
            return;
        root.replaceOutput(root.defaultRecord(observed, String(output.id)));
    }

    onSnapshotChanged: root.reviewSnapshot()
    onInventoryKeyChanged: root.synchronizeDraft(true)

    // Qt can report a change while this page is hidden or the client is
    // confirming a test. Coalesce notifications and fetch once it is safe.
    property bool refreshPending: false
    readonly property string screenGeometry: JSON.stringify(Array.from(Application.screens,
        screen => [screen.name, screen.width, screen.height, screen.virtualX, screen.virtualY, screen.devicePixelRatio]))
    onScreenGeometryChanged: if (root.synchronizedOutputs.length) root.scheduleInventoryRefresh()

    function scheduleInventoryRefresh() {
        displayPreview.cancelDrag();
        root.refreshPending = true;
    }

    Connections {
        target: Application
        function onScreensChanged() {
            root.scheduleInventoryRefresh();
        }
    }
    Timer {
        interval: 120
        running: root.refreshPending && root.visible && !root.busy && !root.confirmationActive
        onTriggered: {
            root.refreshPending = false;
            root.refreshRequested();
        }
    }

    onTopologyDigestChanged: {
        if (root.topologyDigest !== root.synchronizedTopologyDigest)
            root.synchronizeDraft(true);
    }
    onConfirmationStateChanged: {
        if (root.confirmationState === "awaiting-confirmation")
            root.countdownNowMs = Date.now();
        if (root.confirmationState === "idle" && root.previousConfirmationState !== "idle") {
            root.synchronizeDraft(false);
        }
        root.previousConfirmationState = root.confirmationState;
    }

    Component.onCompleted: root.synchronizeDraft(false)

    Timer {
        interval: 250
        repeat: true
        running: root.confirmationState === "awaiting-confirmation"

        onTriggered: root.countdownNowMs = Date.now()
    }

    background: Rectangle {
        color: root.palette.window
    }

    SettingsScrollView {
        id: displayScroll
        objectName: "displaysScrollView"
        anchors.fill: parent
        contentWidth: availableWidth
        clip: true

        ColumnLayout {
            x: Math.max(SettingsMetrics.pageInset, (root.width - width) / 2)
            y: root.contentTopMargin
            width: Math.max(0, Math.min(root.width - 2 * SettingsMetrics.pageInset, 980))
            spacing: SettingsMetrics.sectionGap

            RowLayout {
                Layout.fillWidth: true
                spacing: 14

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 3

                    Label {
                        text: qsTr("Displays")
                        color: root.palette.windowText
                        font.pixelSize: SettingsMetrics.titleSize
                        font.weight: SettingsMetrics.titleWeight
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    Label {
                        Layout.fillWidth: true
                        text: root.writable ? qsTr("Arrange connected outputs and test changes before keeping them.")
                                            : qsTr("Inspect the displays connected to this session.")
                        color: root.palette.placeholderText
                        font.pixelSize: 13
                        wrapMode: Text.Wrap
                    }
                }

                ShellButton {
                    objectName: "refreshDisplaysButton"
                    text: qsTr("Refresh")
                    enabled: !root.busy && !root.confirmationActive
                    icon.name: "view-refresh-symbolic"

                    onClicked: root.refreshRequested()
                }
            }

            ColumnLayout {
                id: brightnessSection
                objectName: "brightnessSection"
                Layout.fillWidth: true
                visible: !!root.backlight

                BrightnessControl {
                    id: brightness
                    Layout.fillWidth: true
                    provider: root.backlight
                }
                Label {
                    objectName: "brightnessUnavailable"
                    Layout.fillWidth: true
                    visible: !brightness.available
                    color: ShellTheme.onSurfaceMuted
                    text: root.backlight?.errorText || qsTr("Brightness controls require a supported display backlight.")
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                }
            }

            Frame {
                objectName: "displayStatusCard"
                Layout.fillWidth: true
                visible: !root.serviceAvailable || !root.writable || root.loadState === "recovered" || root.loadState === "defaulted" || root.managementState !== "managed" || !root.baselineCurrent || root.sharedMutationBusy || !root.sharedApplySafe || root.inventoryChangedWhileEditing || root.errorMessage.length > 0
                padding: 16

                background: Rectangle {
                    color: root.managementState === "conflict" || root.applyState === "failed" || root.confirmationState === "failed" ? ShellTheme.errorContainer : ShellTheme.warningContainer
                    radius: 12
                    border.color: root.managementState === "conflict" || root.applyState === "failed" || root.confirmationState === "failed" ? ShellTheme.errorOutline : ShellTheme.warningOutline
                }

                GridLayout {
                    anchors.fill: parent
                    columns: root.missingConfiguration ? 1 : 2
                    columnSpacing: 14
                    rowSpacing: 10

                    Label {
                        objectName: "displayStatusMessage"
                        Layout.fillWidth: true
                        textFormat: Text.PlainText
                        text: {
                            if (root.unavailableReason.length > 0)
                                return root.unavailableReason;
                            if (root.managementState === "conflict")
                                return qsTr("The managed compositor entrypoint or its ownership state changed unexpectedly. Display changes are locked to preserve it. Preserve the unexpected files and check the entrypoint before continuing.");
                            if (root.discoveryUnavailable)
                                return qsTr("Hyprland did not return the connected displays. Try Refresh again.");
                            if (!root.serviceAvailable)
                                return qsTr("Display settings are unavailable. The compositor settings service may be restarting.");
                            if (root.missingConfiguration) {
                                if (root.busy)
                                    return qsTr("Preparing your compositor settings…");
                                if (root.errorMessage.length > 0)
                                    return qsTr("Could not prepare compositor settings. %1").arg(root.errorMessage);
                                return qsTr("HyprShelld’s generated files are missing. Restore your last working compositor settings or start fresh with the defaults. Your running desktop stays unchanged.");
                            }
                            if (!root.writable)
                                return qsTr("This compositor configuration is read-only and has been preserved.");
                            if (root.managementState === "unmanaged" && root.errorMessage.length > 0)
                                return qsTr("The display operation failed. %1").arg(root.errorMessage);
                            if (root.managementState === "unmanaged" && (root.loadState === "recovered" || root.loadState === "defaulted"))
                                return qsTr("Your saved compositor settings are ready. Review your custom Lua before choosing Take control to apply them.");
                            if (root.loadState === "recovered")
                                return qsTr("Compositor settings were restored from the last known good copy. Review the display layout before changing it.");
                            if (root.loadState === "defaulted")
                                return qsTr("Compositor settings use safe defaults. Review them before continuing.");
                            if (root.managementState === "unmanaged" && root.busy)
                                return qsTr("HyprShelld is preparing to manage your compositor entrypoint. Display changes remain locked until the takeover is verified.");
                            if (root.sharedMutationBusy)
                                return qsTr("Shared visual settings are changing. Display takeover, Apply, and layout testing stay locked until that transition finishes.");
                            if (!root.sharedApplySafe)
                                return qsTr("Shared visual settings are waiting for an exact verified compositor baseline. Display takeover, Apply, and layout testing remain locked.");
                            if (root.errorMessage.length > 0)
                                return qsTr("The display operation failed. %1").arg(root.errorMessage);
                            if (root.managementState === "unmanaged")
                                return qsTr("HyprShelld is not managing your compositor entrypoint yet. Takeover does not import its settings. If hyprland.lua exists, the exact original is preserved privately for recovery when you confirm; if it does not exist, that absence is recorded. Nothing changes until you confirm.");
                            if (root.desiredStaged)
                                return qsTr("Reloadable changes are verified. The remaining configuration is staged for your next sign-in. Display layout tests require a fully active baseline.");
                            if (!root.baselineCurrent)
                                return qsTr("Other compositor settings are waiting to be applied. Apply that exact baseline before testing a display layout.");
                            if (root.inventoryChangedWhileEditing)
                                return qsTr("The connected display inventory changed. Your draft was refreshed so you can review it safely.");
                            return "";
                        }
                        color: root.managementState === "conflict" || root.applyState === "failed" ? ShellTheme.errorContainerForeground : ShellTheme.warningContainerForeground
                        wrapMode: Text.Wrap
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }

                    Flow {
                        Layout.fillWidth: true
                        visible: root.missingConfiguration
                        spacing: 8

                        ShellButton {
                            objectName: "restoreMissingConfiguration"
                            text: qsTr("Restore last working settings")
                            enabled: root.canResolveMissing
                            implicitHeight: Math.max(root.minimumTargetSize, implicitContentHeight + topPadding + bottomPadding)
                            onClicked: missingDialog.review(true)
                        }
                        ShellButton {
                            objectName: "resetMissingConfiguration"
                            text: qsTr("Start fresh")
                            enabled: root.canResolveMissing
                            implicitHeight: Math.max(root.minimumTargetSize, implicitContentHeight + topPadding + bottomPadding)
                            onClicked: missingDialog.review(false)
                        }
                    }

                    ShellButton {
                        objectName: "adoptCompositorButton"
                        implicitHeight: Math.max(root.minimumTargetSize, implicitBackgroundHeight, implicitContentHeight + topPadding + bottomPadding)
                        visible: root.adoptionAvailable
                        text: root.busy ? qsTr("Starting management…") : qsTr("Take control")
                        enabled: root.adoptionEligible
                        Accessible.name: qsTr("Review compositor management takeover")

                        onClicked: displayAdoptionDialog.open()
                    }

                    ShellButton {
                        objectName: "applyCompositorBaselineButton"
                        visible: root.serviceAvailable && root.writable && root.managementState === "managed" && !root.baselineCurrent && !root.desiredStaged
                        text: qsTr("Apply pending changes")
                        enabled: !root.desiredStaged && !root.busy && !root.sharedMutationBusy && root.sharedApplySafe && root.confirmationState === "idle"

                        onClicked: {
                            if (root.serviceAvailable && root.writable
                                    && root.managementState === "managed"
                                    && !root.baselineCurrent && !root.desiredStaged
                                    && !root.busy && !root.sharedMutationBusy
                                    && root.sharedApplySafe && root.confirmationState === "idle")
                                root.applyRequested();
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Arrangement")
                        color: root.palette.text
                        font.pixelSize: SettingsMetrics.headingSize
                        font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                        Accessible.name: text
                    }

                    Label {
                        objectName: "savedDisplayRulesLabel"
                        Layout.maximumWidth: root.width * 0.42
                        wrapMode: Text.Wrap
                        visible: root.offlineRecords.length > 0
                        text: root.offlineRecords.length === 1 ? qsTr("1 other saved display rule preserved") : qsTr("%1 other saved display rules preserved").arg(root.offlineRecords.length)
                        color: root.palette.placeholderText
                        font.pixelSize: 11
                    }
                }

                Label {
                    Layout.fillWidth: true
                    visible: root.previewOutputs.some(e => e.differs)
                    text: qsTr("The saved layout differs from the connected displays. Refresh before testing.")
                    color: root.palette.text
                    wrapMode: Text.Wrap
                    font.pixelSize: 12
                }

                DisplayTopologyPreview {
                    id: displayPreview
                    objectName: "displayTopologyPreview"
                    desktop: root.desktop
                    Layout.fillWidth: true
                    Layout.preferredHeight: width < 520 ? 248 : 310
                    outputs: root.draftOutputs
                    savedOutputs: root.synchronizedOutputs
                    snapEnabled: editor.snapDisplays
                    topology: root.displayInventory
                    selectedId: root.selectedOutputId
                    interactive: root.controlsEnabled

                    onOutputSelected: id => root.selectedOutputId = id
                    onPositionRequested: (id, x, y) => root.setOutputPosition(id, x, y)
                }

                Label {
                    Layout.fillWidth: true
                    visible: root.controlsEnabled
                    text: root.draftDirty && root.draftValidationMessage
                        ? root.draftValidationMessage
                        : qsTr("Drag to arrange. Hold Shift to move freely. Use arrow keys for one logical pixel.")
                    color: root.palette.text
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 8

                    ShellSwitch {
                        objectName: "snapDisplaysSwitch"
                        text: qsTr("Snap displays")
                        checked: editor.snapDisplays
                        enabled: !root.confirmationActive
                        onToggled: {
                            editor.snapDisplays = checked;
                            editor.sync();
                        }
                    }
                    ShellButton {
                        objectName: "undoDisplayLayout"
                        text: qsTr("Undo")
                        enabled: root.controlsEnabled && root.history.length > 0
                        onClicked: root.undo()
                    }
                    ShellButton {
                        objectName: "resetDisplayLayout"
                        text: qsTr("Reset to current layout")
                        enabled: root.controlsEnabled && !root.outputsEqual(root.currentLayout, root.draftOutputs)
                        onClicked: root.edit(root.currentLayout)
                    }
                }
            }

            Flow {
                Layout.fillWidth: true
                spacing: 8

                Repeater {
                    model: root.previewOutputs

                    ShellItemDelegate {
                        required property var modelData

                        objectName: "displaySelector-" + modelData.id
                        text: qsTr("%1  ·  %2").arg(modelData.number).arg(modelData.selector)
                            + (!modelData.enabled ? qsTr("  ·  Off") : modelData.mirrored ? qsTr("  ·  Mirrors %1").arg(modelData.mirror)
                                : modelData.estimated ? qsTr("  ·  Estimated") : "")
                        selectedOption: checked
                        checked: String(modelData.id) === root.selectedOutputId
                        enabled: !root.confirmationActive
                        Accessible.role: Accessible.PageTab
                        Accessible.name: qsTr("Configure %1").arg(text)
                        Accessible.checked: checked

                        onClicked: root.selectedOutputId = String(modelData.id)
                    }
                }
            }

            DisplaySettingsCard {
                objectName: "displaySettingsCard"
                Layout.fillWidth: true
                output: root.selectedOutput
                projected: displayPreview.selected
                observedOutput: root.selectedObservedOutput
                allOutputs: root.draftOutputs
                existingRecord: root.selectedRecordExisted()
                controlsEnabled: root.controlsEnabled

                onOutputRequested: output => root.replaceOutput(output)
                onResetRequested: id => root.resetOutput(id)
            }

            Frame {
                Layout.fillWidth: true
                visible: root.writable
                padding: SettingsMetrics.sectionPadding

                background: SettingsSectionBackground { emphasis: root.previewEnabled ? ShellTheme.primary : "transparent" }

                GridLayout {
                    anchors.fill: parent
                    columns: width < 600 ? 1 : 3
                    columnSpacing: 14

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 3

                        Label {
                            text: root.draftDirty ? root.draftValidationMessage ? qsTr("Review arrangement") : qsTr("Ready to test") : qsTr("No display changes")
                            color: root.palette.text
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                        }

                        Label {
                            Layout.fillWidth: true
                            text: root.draftValidationMessage.length > 0 ? root.draftValidationMessage : qsTr("The test lasts 15 seconds. If you cannot see the confirmation, HyprShelld reverts automatically.")
                            color: root.draftValidationMessage.length > 0 ? ShellTheme.error : root.palette.placeholderText
                            font.pixelSize: 12
                            wrapMode: Text.Wrap
                        }
                    }

                    ShellButton {
                        objectName: "discardDisplayDraftButton"
                        text: qsTr("Discard draft")
                        visible: root.draftDirty
                        enabled: !root.busy && !root.confirmationActive

                        onClicked: root.synchronizeDraft(false)
                    }

                    ShellButton {
                        objectName: "previewDisplayConfigurationButton"
                        text: root.busy ? qsTr("Applying…") : qsTr("Test changes")
                        highlighted: true
                        enabled: root.previewEnabled

                        onClicked: root.previewRequested(root.clone(root.draftOutputs), 15)
                    }
                }
            }

            Item {
                Layout.preferredHeight: 12
            }
        }
    }

    SettingsDialog {
        id: missingDialog

        objectName: "missingConfigurationDialog"
        property bool restoreLastGood: false
        property string reviewedRevision: ""
        readonly property bool eligible: root.canResolveMissing && reviewedRevision === root.revisionToken
        title: restoreLastGood ? qsTr("Restore last working settings?") : qsTr("Start fresh?")
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        focus: true
        width: Math.min(510, (parent?.width ?? 542) - 32)
        implicitHeight: 300
        height: Math.min(implicitHeight, (parent?.height ?? 332) - 32)
        closePolicy: Popup.CloseOnEscape

        function review(restore) {
            if (!root.canResolveMissing || visible)
                return;
            restoreLastGood = restore;
            reviewedRevision = root.revisionToken;
            open();
        }

        onOpened: cancelMissing.forceActiveFocus()
        onEligibleChanged: {
            if (visible && !eligible)
                close();
        }

        contentItem: SettingsScrollView {
            id: missingDetails
            clip: true
            contentWidth: availableWidth
            Label {
                objectName: "missingConfigurationExplanation"
                width: missingDetails.availableWidth
                text: (missingDialog.restoreLastGood
                    ? qsTr("Restore the last compositor settings that HyprShelld successfully applied. This replaces any pending changes.")
                    : qsTr("Replace saved compositor settings, including display rules and shortcuts, with HyprShelld defaults."))
                    + "\n\n" + qsTr("HyprShelld backs up your previous settings. Your running desktop, hyprland.lua and user-custom.lua stay unchanged. Choose Take control separately when you’re ready to apply the settings.")
                color: ShellTheme.onSurface
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.name: text
            }
        }

        footer: SettingsDialog.Actions {
            ShellButton {
                id: cancelMissing
                objectName: "cancelMissingConfiguration"
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
                onClicked: missingDialog.reject()
            }
            ShellButton {
                objectName: "confirmMissingConfiguration"
                text: missingDialog.restoreLastGood ? qsTr("Restore settings") : qsTr("Start fresh")
                enabled: missingDialog.opened && missingDialog.eligible
                highlighted: true
                DialogButtonBox.buttonRole: DialogButtonBox.ActionRole
                onClicked: {
                    if (!enabled)
                        return;
                    missingDialog.close();
                    root.resolveMissingRequested(missingDialog.reviewedRevision, missingDialog.restoreLastGood);
                }
            }
        }
    }

    DisplayAdoptionDialog {
        id: displayAdoptionDialog

        eligible: root.adoptionEligible
        operationBusy: root.busy || root.sharedMutationBusy

        onAdoptionConfirmed: {
            // Recheck the live projection at the final boundary. The dialog
            // also checks this before emitting, but this keeps the mutation
            // signal safe if the page state changes in the same event turn.
            if (root.adoptionEligible)
                root.adoptionRequested();
        }
    }

    Rectangle {
        id: confirmationScrim

        objectName: "displayConfirmationOverlay"
        anchors.fill: parent
        z: 100
        visible: root.confirmationActive
        color: ShellTheme.shadow

        MouseArea {
            anchors.fill: parent
        }

        Frame {
            anchors.centerIn: parent
            width: Math.min(520, parent.width - 48)
            padding: 24

            background: Rectangle {
                color: root.palette.base
                radius: 18
                border.width: 2
                border.color: root.confirmationState === "failed" ? ShellTheme.error : root.palette.highlight
            }

            ColumnLayout {
                anchors.fill: parent
                spacing: 16

                Label {
                    objectName: "displayConfirmationTitle"
                    Layout.fillWidth: true
                    text: {
                        if (root.confirmationState === "failed")
                            return qsTr("Display recovery needs attention");
                        if (root.confirmationState === "reverting")
                            return qsTr("Restoring your displays…");
                        if (root.confirmationState === "committing")
                            return qsTr("Saving your display settings…");
                        if (!root.serviceAvailable && !root.ownsActiveTest)
                            return qsTr("Display confirmation is unavailable");
                        if (!root.confirmationOwned)
                            return qsTr("Another display test is active");
                        return qsTr("Keep these display settings?");
                    }
                    color: root.palette.text
                    font.pixelSize: 22
                    font.weight: Font.DemiBold
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }

                Label {
                    objectName: "displayConfirmationMessage"
                    Layout.fillWidth: true
                    text: {
                        if (root.confirmationState === "failed")
                            return qsTr("The automatic revert could not be verified. Avoid changing more compositor settings. If the desktop health warning reports Compositor settings, you can restart it there; otherwise preserve the current state and seek recovery guidance.");
                        if (root.confirmationState === "reverting")
                            return qsTr("HyprShelld is returning to the last confirmed layout. Please wait.");
                        if (root.confirmationState === "committing")
                            return qsTr("The display layout is confirmed and is being committed. It can no longer be reverted from this prompt.");
                        if (!root.serviceAvailable && !root.ownsActiveTest) {
                            const detail = root.errorMessage.length > 0 ? " " + root.errorMessage : "";
                            return qsTr("This window could not recover the private confirmation capability. The daemon's automatic timeout remains in control.%1").arg(detail);
                        }
                        if (!root.confirmationOwned)
                            return qsTr("This window does not own the test, so it cannot keep or revert it. The initiating session or the daemon timeout remains in control.");
                        if (root.confirmationSecondsRemaining <= 0)
                            return qsTr("The displayed countdown has elapsed. The daemon rejects late confirmation and reverts automatically.");
                        return root.confirmationSecondsRemaining === 1 ? qsTr("Reverting automatically in 1 second.") : qsTr("Reverting automatically in %1 seconds.").arg(root.confirmationSecondsRemaining);
                    }
                    color: root.palette.text
                    font.pixelSize: 14
                    wrapMode: Text.Wrap
                    Accessible.role: root.confirmationState === "failed" ? Accessible.AlertMessage : Accessible.StaticText
                    Accessible.name: text
                }

                ProgressBar {
                    Layout.fillWidth: true
                    visible: root.ownsActiveTest
                    from: 0
                    to: 15
                    value: root.confirmationSecondsRemaining
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: root.ownsActiveTest
                    spacing: 12

                    ShellButton {
                        objectName: "revertDisplayConfigurationButton"
                        Layout.fillWidth: true
                        text: qsTr("Revert now")
                        enabled: !root.busy

                        onClicked: root.revertRequested()
                    }

                    ShellButton {
                        objectName: "confirmDisplayConfigurationButton"
                        Layout.fillWidth: true
                        text: qsTr("Keep changes")
                        highlighted: true
                        enabled: !root.busy

                        onClicked: root.confirmRequested()
                    }
                }
            }
        }
    }
}
