pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Page {
    id: root

    property bool supportsHyprland057: false

    property bool serviceAvailable: false
    property string unavailableReason: ""
    property bool writable: false
    property bool catalogAvailable: false
    property bool bindingsAvailable: false
    property bool bindingsProjectionAvailable: false
    property bool actionCatalogAvailable: false
    property bool busy: false
    property string busyOperation: ""
    property string revisionToken: "0"
    property string managementState: "unmanaged"
    property string applyState: "unavailable"
    property string requiredActivation: "none"
    property string sessionConfigurationState: "unavailable"
    property bool desiredStaged: false
    property string confirmationState: "idle"
    property var defaultBindings: []
    property var brightnessKeyBindings: []
    property var mediaKeyBindings: []
    property var bindings: []
    property var submaps: []
    property var bindingActions: []
    property string bindingsErrorName: ""
    property bool shortcutUpdateFailed: false
    property string bindingsErrorMessage: ""
    property string sharedErrorName: ""
    property string sharedErrorMessage: ""
    property bool retryApplyAvailable: false
    property bool recoveryAvailable: false
    property bool sharedMutationBusy: false
    property bool sharedApplySafe: false
    property real contentTopMargin: SettingsMetrics.pageTop

    // Compare draft and shipped records in the same representation. Qt
    // sequence wrappers (notably modifiers) otherwise compare as objects.
    readonly property var plainDefaults: root.clone(root.listValue(root.defaultBindings)) || []
    property var synchronizedBindings: []
    property var synchronizedSubmaps: []
    property var draftBindings: []
    property var draftSubmaps: []
    property bool projectionInitialized: false
    property bool externalChangeWhileEditing: false
    property string selectedBindingId: ""
    property int currentTab: 0
    property string bindingSearchText: ""
    property int bindingFilterIndex: 0
    property int idCounter: 0
    property string submapEditError: ""

    signal refreshRequested
    signal openDisplaysRequested
    signal saveRequested(var bindings, var submaps)
    signal retryApplyRequested
    signal recoveryRequested
    signal backRequested

    readonly property bool revisionTokenValid: /^(0|[1-9][0-9]*)$/.test(revisionToken)
    readonly property bool displayTestActive: confirmationState !== "idle" || managementState === "preview"
    readonly property bool draftDirty: projectionInitialized && (!root.valuesEqual(draftBindings, synchronizedBindings) || !root.valuesEqual(draftSubmaps, synchronizedSubmaps))
    readonly property string draftIssue: bindingsProjectionAvailable && actionCatalogAvailable
        ? root.validateDraft() : ""
    readonly property bool mutationAllowed: serviceAvailable && writable && catalogAvailable
        && bindingsProjectionAvailable && actionCatalogAvailable && revisionTokenValid
        && !busy && !sharedMutationBusy && sharedApplySafe && !externalChangeWhileEditing
        && !displayTestActive && managementState === "managed"
    readonly property bool controlsEnabled: mutationAllowed && bindingsAvailable
    readonly property bool saveEnabled: controlsEnabled && draftDirty && draftIssue.length === 0
    readonly property bool retryEnabled: retryApplyAvailable && mutationAllowed
        && !draftDirty && draftIssue.length === 0 && !desiredStaged
    readonly property bool recoveryEnabled: recoveryAvailable && serviceAvailable
        && writable && revisionTokenValid && managementState === "managed"
        && !busy && !sharedMutationBusy && !displayTestActive
        && !draftDirty && !externalChangeWhileEditing
    readonly property bool compactPage: width < 760
    readonly property var selectedBinding: root.bindingById(selectedBindingId)
    readonly property string selectedBindingOrigin: root.bindingOrigin(root.selectedBinding)
    readonly property bool selectedBindingCanReset: root.isDefaultBinding(root.selectedBinding) && selectedBindingOrigin !== "default"
    readonly property var visibleBindings: root.filteredBindings()
    readonly property var missingBrightnessKeys: root.unclaimedKeys(brightnessKeyBindings)
    readonly property var missingMediaKeys: root.unclaimedKeys(mediaKeyBindings)
    readonly property bool bindingViewFiltered: bindingSearchText.trim().length > 0 || bindingFilterIndex !== 0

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

    function clone(value) {
        try {
            return JSON.parse(JSON.stringify(value));
        } catch (error) {
            return null;
        }
    }

    function valuesEqual(left, right) {
        try {
            return JSON.stringify(root.canonicalValue(left)) === JSON.stringify(root.canonicalValue(right));
        } catch (error) {
            return false;
        }
    }

    function canonicalValue(value) {
        if (Array.isArray(value))
            return value.map(item => root.canonicalValue(item));
        if (value && typeof value === "object") {
            const result = {};
            for (const key of Object.keys(value).sort())
                result[key] = root.canonicalValue(value[key]);
            return result;
        }
        return value;
    }

    function stableId(prefix) {
        root.idCounter += 1;
        return String(prefix) + "-" + String(Date.now()) + "-" + String(root.idCounter);
    }

    function normalizedBindingChord(record) {
        if (!record || typeof record !== "object")
            return "";
        const order = ["super", "ctrl", "alt", "shift", "caps", "mod2", "mod3", "mod5"];
        const selected = new Set(root.listValue(record.modifiers).map(value => String(value).toLowerCase()));
        const modifiers = order.filter(value => selected.has(value));
        return String(record.submap || "") + "|" + modifiers.join("+") + "|" + String(record.key || "").toLowerCase();
    }

    function plainBinding(record) {
        const result = root.clone(record);
        if (!result)
            return null;
        delete result._bindingOrigin;
        delete result._defaultId;
        return result;
    }

    function defaultBindingById(id) {
        return root.plainDefaults.find(record => record && record.id === id) || null;
    }

    function bindingOrigin(record) {
        return record && typeof record._bindingOrigin === "string" ? record._bindingOrigin : "custom";
    }

    function isDefaultBinding(record) {
        return record && typeof record._defaultId === "string" && record._defaultId.length > 0;
    }

    function bindingMatchesDefault(record) {
        if (!root.isDefaultBinding(record))
            return false;
        const baseline = root.defaultBindingById(record._defaultId);
        const authored = root.plainBinding(record);
        return baseline !== null && authored !== null && root.valuesEqual(authored, baseline);
    }

    function effectiveBindings(userBindings) {
        const defaults = root.plainDefaults;
        const users = root.clone(root.listValue(userBindings));
        if (!defaults || !users)
            return null;
        const consumed = new Set();
        const result = [];
        for (const baseline of defaults) {
            let index = users.findIndex((record, candidateIndex) => !consumed.has(candidateIndex) && record && record.id === baseline.id);
            if (index < 0) {
                const chord = root.normalizedBindingChord(baseline);
                index = users.findIndex((record, candidateIndex) => !consumed.has(candidateIndex) && root.normalizedBindingChord(record) === chord);
            }
            let effective = root.clone(baseline);
            if (index >= 0) {
                consumed.add(index);
                effective = root.clone(users[index]);
                effective.id = baseline.id;
                effective._bindingOrigin = root.valuesEqual(effective, baseline)
                    ? "default" : effective.enabled === false ? "disabled" : "override";
            } else {
                effective._bindingOrigin = "default";
            }
            effective._defaultId = baseline.id;
            result.push(effective);
        }
        for (let index = 0; index < users.length; ++index) {
            if (consumed.has(index))
                continue;
            const custom = root.clone(users[index]);
            custom._bindingOrigin = "custom";
            result.push(custom);
        }
        return result;
    }

    function persistedBindings(records) {
        const result = [];
        for (const record of root.listValue(records)) {
            const authored = root.plainBinding(record);
            if (!authored)
                continue;
            if (root.isDefaultBinding(record)) {
                const baseline = root.defaultBindingById(record._defaultId);
                authored.id = record._defaultId;
                if (baseline !== null && root.valuesEqual(authored, baseline))
                    continue;
            }
            result.push(authored);
        }
        return result;
    }

    function keycapLabel(key) {
        switch (String(key).toLowerCase()) {
        case "xf86audioplay": return qsTr("Play");
        case "xf86audiopause": return qsTr("Pause");
        case "xf86audioprev": return qsTr("Prev");
        case "xf86audionext": return qsTr("Next");
        case "xf86audiostop": return qsTr("Stop");
        default: return key;
        }
    }

    function filteredBindings() {
        const query = root.bindingSearchText.trim().toLowerCase();
        return root.listValue(root.draftBindings).filter(record => {
            const origin = root.bindingOrigin(record);
            if (root.bindingFilterIndex === 1 && origin === "default")
                return false;
            if (root.bindingFilterIndex === 2 && !root.isDefaultBinding(record))
                return false;
            if (root.bindingFilterIndex === 3 && root.isDefaultBinding(record))
                return false;
            if (query.length === 0)
                return true;
            const searchable = [
                record.description || "",
                record.key || "",
                record.action || "",
                record.submap || "",
                root.listValue(record.modifiers).join(" "),
                origin
            ].join(" ").toLowerCase();
            return searchable.includes(query);
        });
    }

    function bindingById(id) {
        for (const record of root.listValue(root.draftBindings)) {
            if (record && record.id === id)
                return record;
        }
        return null;
    }

    function bindingIndex(id) {
        return root.listValue(root.draftBindings).findIndex(record => record && record.id === id);
    }

    function submapIndex(id) {
        return root.listValue(root.draftSubmaps).findIndex(record => record && record.id === id);
    }

    function actionTypeOf(action) {
        if (!action || typeof action !== "object")
            return "dispatcher";
        if (typeof action.actionType === "string")
            return action.actionType;
        if (action.kind === "defaultApp" || action.kind === "hyprshelld")
            return action.kind;
        return "dispatcher";
    }

    function actionIdOf(action) {
        return action && typeof action.id === "string" ? action.id : "";
    }

    function actionExists(type, id) {
        return root.listValue(root.bindingActions).some(action => root.actionTypeOf(action) === type && root.actionIdOf(action) === id);
    }

    function defaultAction() {
        const actions = root.listValue(root.bindingActions);
        const preferred = ["window.close", "no_op"];
        for (const id of preferred) {
            const match = actions.find(action => root.actionTypeOf(action) === "dispatcher" && root.actionIdOf(action) === id);
            if (match)
                return match;
        }
        return actions.length > 0 ? actions[0] : null;
    }

    function defaultOptions() {
        return {
            repeating: false,
            locked: false,
            release: false,
            nonConsuming: false,
            autoConsuming: false,
            transparent: false,
            ignoreMods: false,
            dontInhibit: false,
            longPress: false,
            submapUniversal: false,
            click: false,
            drag: false,
            allowInputCapture: false
        };
    }

    function availableNewBindingChord() {
        const used = new Set(root.listValue(root.draftBindings).map(record => root.normalizedBindingChord(record)));
        const modifierCandidates = [
            ["super"],
            ["super", "shift"],
            ["super", "ctrl"],
            ["super", "alt"],
            []
        ];
        const modifierIdentities = new Set(modifierCandidates.map(modifiers => modifiers.join("+")));
        const modifierOrder = ["super", "ctrl", "alt", "shift", "caps", "mod2", "mod3", "mod5"];
        for (let mask = 0; mask < 256; ++mask) {
            const modifiers = [];
            for (let bit = 0; bit < modifierOrder.length; ++bit) {
                if ((mask & (1 << bit)) !== 0)
                    modifiers.push(modifierOrder[bit]);
            }
            const identity = modifiers.join("+");
            if (!modifierIdentities.has(identity)) {
                modifierIdentities.add(identity);
                modifierCandidates.push(modifiers);
            }
        }
        for (const modifiers of modifierCandidates) {
            for (let functionKey = 13; functionKey <= 35; ++functionKey) {
                const key = "F" + String(functionKey);
                const candidate = { modifiers: modifiers, key: key, submap: "" };
                if (!used.has(root.normalizedBindingChord(candidate)))
                    return { modifiers: modifiers.slice(), key: key };
            }
        }
        return null;
    }

    function unclaimedKeys(presets) {
        // Check equivalent global dispatchers and XKB keycodes even for disabled shortcuts.
        const targets = {
            "hyprshelld.display.brightnessUp": "hyprshelld:brightness-up",
            "hyprshelld.display.brightnessDown": "hyprshelld:brightness-down",
            "hyprshelld.media.playPause": "hyprshelld:media-play-pause",
            "hyprshelld.media.previous": "hyprshelld:media-previous",
            "hyprshelld.media.next": "hyprshelld:media-next"
        };
        const codes = {
            XF86MonBrightnessUp: ["code:233"],
            XF86MonBrightnessDown: ["code:232"],
            XF86AudioPlay: ["code:172", "code:208", "code:215"],
            XF86AudioPause: ["code:209"],
            XF86AudioPrev: ["code:173"],
            XF86AudioNext: ["code:171"],
            XF86AudioStop: ["code:174"]
        };
        return root.listValue(presets).filter(candidate => {
            const target = candidate.action === "global" ? candidate.arguments.name : targets[candidate.action];
            const keys = [candidate.key.toLowerCase()].concat(codes[candidate.key] || []);
            return !root.draftBindings.some(record => {
                if (record.id === candidate.id)
                    return true;
                if (record.action === "global" ? record.arguments?.name === target
                        : record.actionType === candidate.actionType && record.action === candidate.action)
                    return true;
                return (!record.submap || record.options?.submapUniversal)
                    && (!root.listValue(record.modifiers).length || record.options?.ignoreMods)
                    && keys.includes(String(record.key).toLowerCase());
            });
        });
    }

    function addBrightnessKeys() {
        root.addHardwareKeys(root.missingBrightnessKeys);
    }

    function addMediaKeys() {
        root.addHardwareKeys(root.missingMediaKeys);
    }

    function addHardwareKeys(additions) {
        if (!root.controlsEnabled || !additions.length
            || root.persistedBindings(root.draftBindings).length + additions.length > 2048)
            return;
        // Match the projected user layer so the saved snapshot acknowledges this draft.
        const records = root.clone(additions);
        for (const record of records)
            record._bindingOrigin = "custom";
        root.draftBindings = root.draftBindings.concat(records);
    }

    function addBinding() {
        if (!root.controlsEnabled || root.persistedBindings(root.draftBindings).length >= 2048)
            return;
        const action = root.defaultAction();
        const chord = root.availableNewBindingChord();
        if (!action || !chord)
            return;
        const record = {
            id: root.stableId("binding"),
            modifiers: chord.modifiers,
            key: chord.key,
            actionType: root.actionTypeOf(action),
            action: root.actionIdOf(action),
            arguments: {},
            description: qsTr("New shortcut"),
            enabled: true,
            submap: "",
            options: root.defaultOptions(),
            _bindingOrigin: "custom"
        };
        const next = root.clone(root.draftBindings);
        next.push(record);
        root.draftBindings = next;
        root.selectedBindingId = record.id;
        root.currentTab = 0;
    }

    function replaceBinding(record) {
        if (!root.controlsEnabled || !record || typeof record.id !== "string")
            return;
        const index = root.bindingIndex(record.id);
        if (index < 0)
            return;
        const next = root.clone(root.draftBindings);
        const replacement = root.clone(record);
        if (root.isDefaultBinding(replacement)) {
            replacement.id = replacement._defaultId;
            replacement._bindingOrigin = root.bindingMatchesDefault(replacement)
                ? "default" : replacement.enabled === false ? "disabled" : "override";
        }
        next[index] = replacement;
        root.draftBindings = next;
    }

    function removeBinding(id) {
        if (!root.controlsEnabled)
            return;
        const index = root.bindingIndex(id);
        if (index < 0)
            return;
        const next = root.clone(root.draftBindings);
        if (root.isDefaultBinding(next[index])) {
            next[index].enabled = false;
            next[index]._bindingOrigin = "disabled";
            root.draftBindings = next;
            return;
        }
        next.splice(index, 1);
        root.draftBindings = next;
        root.selectedBindingId = next.length > 0 ? next[Math.min(index, next.length - 1)].id : "";
    }

    function resetBinding(id) {
        if (!root.controlsEnabled)
            return;
        const index = root.bindingIndex(id);
        if (index < 0 || !root.isDefaultBinding(root.draftBindings[index]))
            return;
        const baseline = root.clone(root.defaultBindingById(root.draftBindings[index]._defaultId));
        if (!baseline)
            return;
        baseline._bindingOrigin = "default";
        baseline._defaultId = baseline.id;
        const next = root.clone(root.draftBindings);
        next[index] = baseline;
        root.draftBindings = next;
    }

    function canMoveBinding(id) {
        const record = root.bindingById(id);
        return record !== null && !root.isDefaultBinding(record);
    }

    function moveBinding(id, delta) {
        if (!root.controlsEnabled)
            return;
        const index = root.bindingIndex(id);
        const destination = index + delta;
        if (index < 0 || destination < 0 || destination >= root.draftBindings.length)
            return;
        const next = root.clone(root.draftBindings);
        const moved = next.splice(index, 1)[0];
        next.splice(destination, 0, moved);
        root.draftBindings = next;
    }

    function addSubmap() {
        if (!root.controlsEnabled || root.draftSubmaps.length >= 256)
            return;
        const taken = new Set(root.draftSubmaps.map(record => record.name));
        let suffix = 1;
        let name = "mode";
        while (taken.has(name)) {
            suffix += 1;
            name = "mode" + suffix;
        }
        const next = root.clone(root.draftSubmaps);
        next.push({
            id: root.stableId("submap"),
            name: name,
            reset: "",
            enabled: true
        });
        root.draftSubmaps = next;
        root.currentTab = 1;
    }

    function modifySubmap(id, field, value) {
        if (!root.controlsEnabled || !["name", "reset", "enabled"].includes(field))
            return false;
        const index = root.submapIndex(id);
        if (index < 0)
            return false;
        if (field === "name" && (typeof value !== "string" || value.length < 1
                || value.length > 256 || value === "reset" || value.includes("\0")
                || root.draftSubmaps.some(record => record.id !== id && record.name === value))) {
            root.submapEditError = qsTr("The name was not changed. Use a unique submap name of 1–256 characters; reset is reserved for Global.");
            return false;
        }
        root.submapEditError = "";
        const nextSubmaps = root.clone(root.draftSubmaps);
        const previousName = nextSubmaps[index].name;
        nextSubmaps[index][field] = value;
        let nextBindings = root.draftBindings;
        if (field === "name" && previousName !== value) {
            nextBindings = root.clone(root.draftBindings);
            for (const binding of nextBindings) {
                if (binding.submap === previousName)
                    binding.submap = value;
                if (root.submapActionTarget(binding) === previousName)
                    binding.arguments.name = value;
                if (root.isDefaultBinding(binding)) {
                    binding._bindingOrigin = root.bindingMatchesDefault(binding)
                        ? "default" : binding.enabled === false ? "disabled" : "override";
                }
            }
            for (const submap of nextSubmaps) {
                if (submap.reset === previousName)
                    submap.reset = value;
            }
        }
        root.draftSubmaps = nextSubmaps;
        if (nextBindings !== root.draftBindings)
            root.draftBindings = nextBindings;
        return true;
    }

    function removeSubmap(id) {
        if (!root.controlsEnabled || root.submapRemovalIssue(id).length > 0)
            return;
        const index = root.submapIndex(id);
        if (index < 0)
            return;
        const nextSubmaps = root.clone(root.draftSubmaps);
        nextSubmaps.splice(index, 1);
        root.draftSubmaps = nextSubmaps;
    }

    function submapActionTarget(binding) {
        return binding && binding.actionType === "dispatcher"
            && binding.action === "submap" && binding.arguments
            && typeof binding.arguments.name === "string"
            ? binding.arguments.name : null;
    }

    function submapRemovalIssue(id) {
        const index = root.submapIndex(id);
        if (index < 0)
            return qsTr("This submap is no longer available.");
        const name = root.draftSubmaps[index].name;
        if (root.draftBindings.some(binding => binding.submap === name
                || root.submapActionTarget(binding) === name)
                || root.draftSubmaps.some(submap => submap.id !== id && submap.reset === name)) {
            return qsTr("Before removing this submap, move or remove its shortcuts and update every Submap action and Reset target that names it. Disabled references also count; shortcuts are never moved to Global automatically.");
        }
        return "";
    }

    function moveSubmap(id, delta) {
        if (!root.controlsEnabled)
            return;
        const index = root.submapIndex(id);
        const destination = index + delta;
        if (index < 0 || destination < 0 || destination >= root.draftSubmaps.length)
            return;
        const next = root.clone(root.draftSubmaps);
        const moved = next.splice(index, 1)[0];
        next.splice(destination, 0, moved);
        root.draftSubmaps = next;
    }

    function synchronizeProjection(force) {
        // A refresh temporarily clears the catalog and collection. Neither
        // is a remote edit and neither should replace an in-progress draft.
        if (!force && (!root.bindingsProjectionAvailable || !root.actionCatalogAvailable || root.busy))
            return;
        const nextBindings = root.effectiveBindings(root.bindings);
        const nextSubmaps = root.clone(root.listValue(root.submaps));
        if (!nextBindings || !nextSubmaps)
            return;
        if (!root.projectionInitialized || force) {
            root.submapEditError = "";
            root.synchronizedBindings = root.clone(nextBindings);
            root.synchronizedSubmaps = root.clone(nextSubmaps);
            root.draftBindings = root.clone(nextBindings);
            root.draftSubmaps = root.clone(nextSubmaps);
            root.projectionInitialized = true;
            root.externalChangeWhileEditing = false;
            if (root.bindingIndex(root.selectedBindingId) < 0) {
                root.selectedBindingId = !root.compactPage && root.draftBindings.length > 0 ? root.draftBindings[0].id : "";
            }
            return;
        }
        if (root.valuesEqual(nextBindings, root.synchronizedBindings) && root.valuesEqual(nextSubmaps, root.synchronizedSubmaps)) {
            return;
        }
        if (root.valuesEqual(nextBindings, root.draftBindings) && root.valuesEqual(nextSubmaps, root.draftSubmaps)) {
            root.synchronizedBindings = root.clone(nextBindings);
            root.synchronizedSubmaps = root.clone(nextSubmaps);
            root.externalChangeWhileEditing = false;
            return;
        }
        if (root.draftDirty) {
            root.externalChangeWhileEditing = true;
            return;
        }
        root.synchronizedBindings = root.clone(nextBindings);
        root.synchronizedSubmaps = root.clone(nextSubmaps);
        root.draftBindings = root.clone(nextBindings);
        root.draftSubmaps = root.clone(nextSubmaps);
        root.externalChangeWhileEditing = false;
    }

    function keyValid(key) {
        const value = String(key || "");
        if (value.startsWith("code:")) {
            const code = value.slice(5);
            return /^(?:0|[1-9][0-9]{0,9})$/.test(code) && Number(code) <= 4294967294;
        }
        return ["catchall", "mouse_down", "mouse_up", "mouse_left", "mouse_right"].includes(value) || /^mouse:(?:27[2-9]|2[89][0-9]|[3-6][0-9]{2}|7[0-5][0-9]|76[0-7])$/.test(value) || /^(?!(?:catchall|mouse_down|mouse_up|mouse_left|mouse_right)$)[A-Za-z0-9_]{1,64}$/.test(value);
    }

    function bindingIssue(record, seenIds, seenChords, submapNames) {
        if (!record || typeof record !== "object" || Array.isArray(record))
            return qsTr("A shortcut record is invalid.");
        if (typeof record.id !== "string" || !/^[A-Za-z0-9][A-Za-z0-9._:-]{0,127}$/.test(record.id) || seenIds.has(record.id)) {
            return qsTr("Shortcut IDs must be unique stable identifiers.");
        }
        seenIds.add(record.id);
        const modifiers = root.listValue(record.modifiers);
        const allowedModifiers = ["shift", "caps", "ctrl", "alt", "mod2", "mod3", "super", "mod5"];
        if (modifiers.length > 8 || new Set(modifiers).size !== modifiers.length || modifiers.some(value => !allowedModifiers.includes(value))) {
            return qsTr("%1 has invalid modifiers.").arg(record.id);
        }
        if (!root.keyValid(record.key))
            return qsTr("%1 has an invalid key token.").arg(record.id);
        if (!["dispatcher", "defaultApp", "hyprshelld"].includes(record.actionType) || !root.actionExists(record.actionType, record.action)) {
            return qsTr("%1 does not select a reviewed action.").arg(record.id);
        }
        const selectedAction = root.listValue(root.bindingActions).find(action =>
            root.actionTypeOf(action) === record.actionType && root.actionIdOf(action) === record.action);
        if (record.enabled && selectedAction && selectedAction.runtimeAvailable === false) {
            return qsTr("%1 cannot run this action. %2 Disable the shortcut or choose an available action.").arg(record.id).arg(selectedAction.unavailableReason || qsTr("Its action service is unavailable."));
        }
        if (!record.arguments || typeof record.arguments !== "object" || Array.isArray(record.arguments) || Object.keys(record.arguments).length > 16) {
            return qsTr("%1 has invalid action arguments.").arg(record.id);
        }
        if (typeof record.description !== "string" || record.description.length < 1 || record.description.length > 512 || record.description.includes("\0")) {
            return qsTr("%1 needs a description of 1–512 characters.").arg(record.id);
        }
        if (typeof record.enabled !== "boolean" || typeof record.submap !== "string" || record.submap.length > 256 || (record.submap.length > 0 && !submapNames.has(record.submap))) {
            return qsTr("%1 references an invalid submap.").arg(record.id);
        }
        if (record.enabled && record.submap.length > 0
                && !root.draftSubmaps.some(submap => submap.name === record.submap && submap.enabled)) {
            return qsTr("%1 belongs to a disabled submap.").arg(record.id);
        }
        if (record.actionType === "dispatcher" && record.action === "submap") {
            const target = root.submapActionTarget(record);
            if (target === null || (target !== "reset" && !submapNames.has(target)))
                return qsTr("%1 needs a Submap action target: a known name or reset for Global.").arg(record.id);
            if (record.enabled && target !== "reset"
                    && (!root.draftSubmaps.some(submap => submap.name === target && submap.enabled)
                        || !root.draftBindings.some(binding => binding.submap === target && binding.enabled))) {
                return qsTr("%1 enters a disabled or empty submap.").arg(record.id);
            }
        }
        if (record.key === "catchall" && record.submap.length === 0)
            return qsTr("Catch-all shortcuts must belong to a submap.");
        const options = record.options;
        const optionKeys = ["repeating", "locked", "release", "nonConsuming", "autoConsuming", "transparent", "ignoreMods", "dontInhibit", "longPress", "submapUniversal", "click", "drag", "allowInputCapture"];
        if (!options || typeof options !== "object" || Array.isArray(options) || optionKeys.some(key => typeof options[key] !== "boolean")) {
            return qsTr("%1 has incomplete binding behavior.").arg(record.id);
        }
        const actualOptionKeys = Object.keys(options);
        if (root.supportsHyprland057 && actualOptionKeys.includes("mouse")) {
            if (options.mouse !== true || options.repeating || options.release || options.locked)
                return qsTr("Mouse handling cannot be combined with repeat, release or locked mode.");
            optionKeys.push("mouse");
        }
        if (actualOptionKeys.some(key => !optionKeys.includes(key) && key !== "device")) {
            return qsTr("%1 has an unknown binding option.").arg(record.id);
        }
        if (options.click && options.drag)
            return qsTr("A shortcut cannot be both click and drag.");
        if ((options.click || options.drag) && !options.release)
            return qsTr("Click and drag shortcuts must trigger on release.");
        if (options.repeating && (options.release || options.click || options.drag || options.longPress)) {
            return qsTr("Repeating conflicts with release, click, drag, or long press.");
        }
        if (options.device !== undefined) {
            const device = options.device;
            if (!device || typeof device !== "object" || Array.isArray(device) || typeof device.inclusive !== "boolean" || !Array.isArray(device.list) || device.list.length > 64 || device.list.length !== new Set(device.list).size || device.list.some(value => typeof value !== "string" || value.length < 1 || value.length > 512)) {
                return qsTr("%1 has an invalid device filter.").arg(record.id);
            }
        }
        const chord = root.normalizedBindingChord(record);
        if (seenChords.has(chord))
            return qsTr("Two shortcuts use the same chord in one submap.");
        seenChords.add(chord);
        return "";
    }

    function validateDraft() {
        if (!root.projectionInitialized)
            return qsTr("Waiting for the shortcut projection.");
        if (root.persistedBindings(root.draftBindings).length > 2048)
            return qsTr("At most 2048 shortcuts can be managed.");
        if (root.draftSubmaps.length > 256)
            return qsTr("At most 256 submaps can be managed.");
        const submapIds = new Set();
        const submapNames = new Set();
        for (const record of root.draftSubmaps) {
            if (!record || typeof record !== "object" || Array.isArray(record) || typeof record.id !== "string" || !/^[A-Za-z0-9][A-Za-z0-9._:-]{0,127}$/.test(record.id) || submapIds.has(record.id)) {
                return qsTr("Submap IDs must be unique stable identifiers.");
            }
            submapIds.add(record.id);
            if (typeof record.name !== "string" || record.name.length < 1 || record.name.length > 256 || record.name === "reset" || record.name.includes("\0") || submapNames.has(record.name)) {
                return qsTr("Submap names must be non-empty and unique; reset is reserved for Global.");
            }
            submapNames.add(record.name);
            if (typeof record.reset !== "string" || record.reset.length > 256 || typeof record.enabled !== "boolean") {
                return qsTr("A submap has an invalid reset target or state.");
            }
        }
        for (const record of root.draftSubmaps) {
            if (record.reset.length > 0 && record.reset !== "reset" && !submapNames.has(record.reset))
                return qsTr("Submap %1 has an unknown reset target.").arg(record.name);
            if (record.enabled && record.reset.length > 0 && record.reset !== "reset"
                    && !root.draftSubmaps.some(submap => submap.name === record.reset && submap.enabled)) {
                return qsTr("Submap %1 resets to a disabled submap.").arg(record.name);
            }
            const visited = new Set([record.name]);
            let target = record.reset;
            while (target.length > 0 && target !== "reset" && submapNames.has(target)) {
                if (visited.has(target))
                    return qsTr("Submap reset targets cannot form a cycle.");
                visited.add(target);
                target = root.draftSubmaps.find(submap => submap.name === target).reset;
            }
            if (record.enabled && !root.draftBindings.some(binding => binding.enabled && binding.submap === record.name))
                return qsTr("Submap %1 needs at least one enabled shortcut.").arg(record.name);
        }
        const bindingIds = new Set();
        const chords = new Set();
        for (const record of root.draftBindings) {
            const issue = root.bindingIssue(record, bindingIds, chords, submapNames);
            if (issue.length > 0)
                return issue;
        }
        return "";
    }

    function selectedBindingIssue() {
        if (!root.selectedBinding || !root.bindingsProjectionAvailable || !root.actionCatalogAvailable)
            return "";
        const ids = new Set();
        const chords = new Set();
        const names = new Set(root.draftSubmaps.map(record => record.name));
        for (const record of root.draftBindings) {
            const issue = root.bindingIssue(record, ids, chords, names);
            if (record.id === root.selectedBinding.id)
                return issue;
            if (issue.length > 0)
                return "";
        }
        return "";
    }

    function statusMessage() {
        const detail = root.bindingsErrorMessage.length > 0 ? " " + root.bindingsErrorMessage : "";
        if (root.unavailableReason.length > 0)
            return root.unavailableReason;
        if (!root.serviceAvailable)
            return qsTr("Shortcut settings are unavailable.%1").arg(detail);
        if (root.displayTestActive)
            return qsTr("A display test is active. Shortcut changes are locked.");
        if (root.managementState === "conflict")
            return qsTr("The managed compositor entrypoint changed unexpectedly.%1").arg(detail);
        if (!root.writable)
            return qsTr("Shortcuts are read-only. Your active Hyprland shortcuts may differ from the HyprShelld defaults and saved shortcuts shown here.");
        if (root.managementState === "unmanaged")
            return qsTr("HyprShelld is not managing the Hyprland entrypoint yet. Review takeover from Displays before editing shortcuts.");
        if (root.busy)
            return root.busyOperation === "recover" ? qsTr("Restoring the last working compositor configuration…")
                : root.busyOperation.endsWith("apply") ? qsTr("Applying the exact saved compositor revision…")
                : qsTr("Saving and verifying ordered Lua shortcuts…");
        if (!root.catalogAvailable || !root.actionCatalogAvailable)
            return qsTr("The reviewed option or action catalog is unavailable.%1").arg(detail);
        if (!root.bindingsProjectionAvailable)
            return qsTr("The active bindings and submaps could not be projected safely.%1").arg(detail);
        if (!root.revisionTokenValid)
            return qsTr("The exact desired-state revision is unavailable.");
        if (root.externalChangeWhileEditing)
            return qsTr("Shortcuts changed outside this draft. Load Current before saving.");
        if (root.submapEditError.length > 0)
            return root.submapEditError;
        if (root.bindingsErrorMessage.length > 0)
            return root.bindingsErrorMessage;
        if (root.sharedErrorMessage.length > 0)
            return root.sharedErrorMessage;
        if (root.sharedMutationBusy || !root.sharedApplySafe)
            return qsTr("Waiting for shared compositor settings to finish synchronizing.");
        if (!root.bindingsAvailable && !root.retryApplyAvailable)
            return qsTr("Shortcut changes are waiting for a verified compositor configuration.");
        if ((root.retryApplyAvailable || root.recoveryAvailable) && root.draftDirty)
            return qsTr("Save or discard your shortcut draft before retrying apply or restoring the last working configuration.");
        if (root.desiredStaged)
            return qsTr("Reloadable changes are verified. The saved shortcuts are staged for your next sign-in and are not active in this session.");
        if (root.shortcutUpdateFailed && root.applyState === "current")
            return root.sharedErrorMessage || qsTr("The Super+Q update failed. This shortcut may still force quit applications. Failed checks retry at sign-in. After a failed reload, fix any Hyprland errors and apply a shortcut change.");
        if (root.sessionConfigurationState === "observed-at-startup" && root.applyState === "current")
            return qsTr("The saved configuration was observed at compositor startup and verified.");
        if (root.applyState !== "current") {
            return root.requiredActivation === "restart" ? qsTr("The shortcuts are saved but still need staging for your next sign-in. Retry apply to stage the saved shortcuts.") : qsTr("The saved shortcuts are waiting for activation.");
        }
        return "";
    }

    onBindingsChanged: root.synchronizeProjection(false)
    onPlainDefaultsChanged: root.synchronizeProjection(false)
    onBindingsProjectionAvailableChanged: root.synchronizeProjection(false)
    onActionCatalogAvailableChanged: root.synchronizeProjection(false)
    onBusyChanged: root.synchronizeProjection(false)
    onSubmapsChanged: root.synchronizeProjection(false)
    Component.onCompleted: root.synchronizeProjection(true)

    background: Rectangle {
        color: "transparent"
    }

    ColumnLayout {
        anchors {
            fill: parent
            topMargin: root.contentTopMargin
            leftMargin: SettingsMetrics.pageInset
            rightMargin: SettingsMetrics.pageInset
            bottomMargin: 20
        }
        spacing: root.height < 540 ? Math.min(14, SettingsMetrics.sectionGap) : SettingsMetrics.sectionGap

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            ShellToolButton {
                text: "‹"
                font.pixelSize: 28
                implicitWidth: 44
                implicitHeight: 44
                Accessible.name: qsTr("Back to Hyprland categories")
                onClicked: root.backRequested()
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2

                Label {
                    Layout.fillWidth: true
                    text: qsTr("Shortcuts & Submaps")
                    color: root.palette.windowText
                    font.pixelSize: SettingsMetrics.titleSize
                    font.weight: SettingsMetrics.titleWeight
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.Heading
                    Accessible.name: text
                }

                Label {
                    Layout.fillWidth: true
                    visible: !root.compactPage && root.writable
                    text: qsTr("Edit ordered keybindings and modal submaps. Changes are staged for the next sign-in after apply succeeds.")
                    color: root.palette.placeholderText
                    font.pixelSize: 13
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                }
            }

            Rectangle {
                Layout.preferredWidth: 180
                Layout.preferredHeight: 74
                visible: root.width >= 760
                radius: 16
                color: Qt.rgba(root.palette.highlight.r, root.palette.highlight.g, root.palette.highlight.b, 0.10)
                border.width: 1
                border.color: Qt.rgba(root.palette.highlight.r, root.palette.highlight.g, root.palette.highlight.b, 0.32)

                Row {
                    anchors.centerIn: parent
                    spacing: 6

                    Repeater {
                        model: ["Super", "K"]
                        delegate: Rectangle {
                            id: headerKey
                            required property string modelData
                            width: headerKeyLabel.implicitWidth + 18
                            height: 34
                            radius: 8
                            color: root.palette.button
                            border.width: 1
                            border.color: root.palette.mid
                            Label {
                                id: headerKeyLabel
                                anchors.centerIn: parent
                                text: headerKey.modelData
                                color: root.palette.buttonText
                                font.pixelSize: 11
                                font.weight: Font.DemiBold
                            }
                        }
                    }
                    Label {
                        anchors.verticalCenter: parent.verticalCenter
                        text: "→"
                        color: root.palette.highlight
                        font.pixelSize: 20
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 30
                        height: 30
                        radius: 15
                        color: root.palette.highlight
                        Label {
                            anchors.centerIn: parent
                            text: "✓"
                            color: root.palette.highlightedText
                            font.weight: Font.Bold
                        }
                    }
                }
            }
        }

        Rectangle {
            objectName: "bindingsStatusCard"
            Layout.fillWidth: true
            implicitHeight: statusRow.implicitHeight + 18
            visible: root.statusMessage().length > 0 || root.draftIssue.length > 0
                || root.retryApplyAvailable || root.recoveryAvailable
            radius: 12
            color: root.managementState === "conflict" || root.externalChangeWhileEditing || root.draftIssue.length > 0 ? ShellTheme.errorContainer : ShellTheme.warningContainer
            border.width: 1
            border.color: root.managementState === "conflict" || root.externalChangeWhileEditing || root.draftIssue.length > 0 ? ShellTheme.errorOutline : ShellTheme.warningOutline

            ColumnLayout {
                id: statusRow
                anchors {
                    fill: parent
                    margins: 9
                }
                spacing: 10

                Label {
                    objectName: "bindingsStatusMessage"
                    Layout.fillWidth: true
                    text: root.serviceAvailable && root.writable && root.draftIssue.length > 0 && root.projectionInitialized ? root.draftIssue : root.statusMessage()
                    color: root.managementState === "conflict" || root.externalChangeWhileEditing || root.draftIssue.length > 0 ? ShellTheme.errorContainerForeground : ShellTheme.warningContainerForeground
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                    textFormat: Text.PlainText
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }

                Flow {
                    Layout.fillWidth: true
                    Layout.preferredHeight: childrenRect.height
                    spacing: 8

                    ShellButton {
                        objectName: "loadCurrentBindingsButton"
                        implicitHeight: 44
                        visible: root.externalChangeWhileEditing
                        enabled: !root.busy && !root.sharedMutationBusy && !root.displayTestActive
                            && root.bindingsProjectionAvailable
                        text: qsTr("Load Current")
                        onClicked: {
                            if (enabled)
                                root.synchronizeProjection(true);
                        }
                    }

                    ShellButton {
                        objectName: "refreshBindingsButton"
                        implicitHeight: 44
                        visible: !root.externalChangeWhileEditing && root.statusMessage().length > 0
                        enabled: !root.busy && !root.sharedMutationBusy && !root.displayTestActive
                        text: qsTr("Refresh")
                        onClicked: {
                            if (enabled)
                                root.refreshRequested();
                        }
                    }

                    ShellButton {
                        objectName: "retryApplyBindingsButton"
                        implicitHeight: 44
                        visible: root.writable && root.retryApplyAvailable
                        enabled: root.retryEnabled
                        text: qsTr("Retry apply")
                        Accessible.name: qsTr("Retry applying the exact saved compositor revision")
                        onClicked: {
                            if (root.retryEnabled)
                                root.retryApplyRequested();
                        }
                    }

                    ShellButton {
                        objectName: "recoverBindingsButton"
                        implicitHeight: 44
                        visible: root.writable && root.recoveryAvailable
                        enabled: root.recoveryEnabled
                        text: root.compactPage ? qsTr("Restore…") : qsTr("Restore last working configuration")
                        ToolTip.visible: hovered
                        ToolTip.text: qsTr("Restore last working configuration")
                        Accessible.name: qsTr("Restore last working configuration; review whole-compositor recovery")
                        onClicked: {
                            if (root.recoveryEnabled)
                                bindingsRecoveryDialog.open();
                        }
                    }
                }
            }
        }

        SettingsTabBar {
            objectName: "bindingsTabBar"
            Layout.fillWidth: true
            currentIndex: root.currentTab
            onCurrentIndexChanged: root.currentTab = currentIndex

            SettingsTabButton {
                objectName: "shortcutsTabButton"
                text: qsTr("Shortcuts  %1").arg(root.draftBindings.length)
            }
            SettingsTabButton {
                objectName: "submapsTabButton"
                text: qsTr("Submaps  %1").arg(root.draftSubmaps.length)
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: root.currentTab

            Item {
                RowLayout {
                    anchors.fill: parent
                    spacing: 14

                    ColumnLayout {
                        Layout.fillHeight: true
                        Layout.preferredWidth: root.selectedBinding === null ? parent.width : Math.min(390, parent.width * 0.43)
                        Layout.maximumWidth: root.selectedBinding === null ? parent.width : 430
                        visible: !root.compactPage || root.selectedBinding === null
                        spacing: 10

                        RowLayout {
                            Layout.fillWidth: true
                            Label {
                                Layout.fillWidth: true
                                text: qsTr("Ordered shortcuts")
                                color: root.palette.text
                                font.pixelSize: 16
                                font.weight: Font.DemiBold
                            }
                            ShellButton {
                                objectName: "addBindingButton"
                                implicitHeight: 44
                                text: qsTr("Add Shortcut")
                                enabled: root.controlsEnabled && root.bindingActions.length > 0 && root.persistedBindings(root.draftBindings).length < 2048 && root.availableNewBindingChord() !== null
                                Accessible.description: enabled ? qsTr("Create a custom shortcut with the first unused safe placeholder chord") : qsTr("No additional placeholder chord is available")
                                onClicked: root.addBinding()
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            spacing: 8
                            visible: root.controlsEnabled && (root.missingBrightnessKeys.length > 0 || root.missingMediaKeys.length > 0)
                            readonly property int remaining: 2048 - root.persistedBindings(root.draftBindings).length

                            ShellButton {
                                objectName: "addBrightnessKeysButton"
                                implicitHeight: 44
                                text: qsTr("Add brightness keys")
                                visible: root.missingBrightnessKeys.length > 0
                                enabled: root.missingBrightnessKeys.length <= parent.remaining
                                Accessible.description: qsTr("Add available display brightness shortcuts to the draft")
                                onClicked: root.addBrightnessKeys()
                            }

                            ShellButton {
                                objectName: "addMediaKeysButton"
                                implicitHeight: 44
                                text: qsTr("Add media keys")
                                visible: root.missingMediaKeys.length > 0
                                enabled: root.missingMediaKeys.length <= parent.remaining
                                Accessible.description: qsTr("Add unassigned playback shortcuts to the draft. The Play key toggles play and pause.")
                                onClicked: root.addMediaKeys()
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 8

                            SettingsSearchField {
                                objectName: "bindingSearchField"
                                Layout.fillWidth: true
                                text: root.bindingSearchText
                                placeholderText: qsTr("Search shortcuts…")
                                Accessible.name: qsTr("Search shortcuts")
                                onTextChanged: root.bindingSearchText = text
                            }

                            ShellComboBox {
                                objectName: "bindingOriginFilter"
                                Layout.preferredWidth: 142
                                implicitHeight: 42
                                model: [
                                    qsTr("All"),
                                    qsTr("Changed"),
                                    qsTr("Defaults"),
                                    qsTr("Custom")
                                ]
                                currentIndex: root.bindingFilterIndex
                                Accessible.name: qsTr("Shortcut origin filter")
                                onActivated: index => root.bindingFilterIndex = index
                            }
                        }

                        Label {
                            Layout.fillWidth: true
                            visible: root.bindingViewFiltered
                            text: qsTr("Showing %1 of %2 shortcuts").arg(root.visibleBindings.length).arg(root.draftBindings.length)
                            color: root.palette.placeholderText
                            font.pixelSize: 10
                            textFormat: Text.PlainText
                        }

                        SettingsScrollView {
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            contentWidth: availableWidth
                            clip: true
                            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                            ColumnLayout {
                                width: parent.width
                                spacing: 8

                                Label {
                                    Layout.fillWidth: true
                                    visible: root.visibleBindings.length === 0
                                    text: root.draftBindings.length === 0 ? qsTr("No shipped defaults or custom shortcuts are available.") : qsTr("No shortcuts match this search and filter.")
                                    color: root.palette.placeholderText
                                    font.pixelSize: 13
                                    wrapMode: Text.Wrap
                                    horizontalAlignment: Text.AlignHCenter
                                    topPadding: 30
                                }

                                Repeater {
                                    model: root.visibleBindings

                                    delegate: Rectangle {
                                        id: bindingCard
                                        required property int index
                                        required property var modelData
                                        readonly property int draftIndex: root.bindingIndex(modelData.id)
                                        objectName: "bindingCard" + bindingCard.index
                                        activeFocusOnTab: true
                                        Accessible.role: Accessible.Button
                                        Accessible.name: qsTr("%1, %2").arg(bindingCard.modelData.description)
                                            .arg(root.listValue(bindingCard.modelData.modifiers).concat(bindingCard.modelData.key).join(qsTr(" plus ")))
                                        Accessible.description: root.bindingOrigin(bindingCard.modelData) === "default" ? qsTr("Shipped default shortcut") : root.bindingOrigin(bindingCard.modelData) === "override" ? qsTr("User override shortcut") : root.bindingOrigin(bindingCard.modelData) === "disabled" ? qsTr("Default shortcut disabled by the user") : qsTr("Custom shortcut")
                                        Accessible.onPressAction: root.selectedBindingId = bindingCard.modelData.id
                                        Keys.onSpacePressed: root.selectedBindingId = bindingCard.modelData.id
                                        Keys.onReturnPressed: event => {
                                            root.selectedBindingId = bindingCard.modelData.id;
                                            event.accepted = true;
                                        }
                                        Keys.onEnterPressed: event => {
                                            root.selectedBindingId = bindingCard.modelData.id;
                                            event.accepted = true;
                                        }

                                        Layout.fillWidth: true
                                        implicitHeight: cardRow.implicitHeight + 18
                                        radius: ControlMetrics.fieldRadius
                                        color: root.selectedBindingId === modelData.id ? Qt.rgba(root.palette.highlight.r, root.palette.highlight.g, root.palette.highlight.b, 0.14) : root.palette.base
                                        border.width: bindingCard.activeFocus ? ControlMetrics.focusWidth : 1
                                        border.color: SettingsMetrics.optionOutline(bindingCard.activeFocus,
                                            root.selectedBindingId === modelData.id, bindingSelection.containsMouse)

                                        RowLayout {
                                            id: cardRow
                                            anchors {
                                                fill: parent
                                                margins: 9
                                            }
                                            spacing: 8

                                            Rectangle {
                                                Layout.preferredWidth: 54
                                                Layout.preferredHeight: 34
                                                radius: 8
                                                color: root.palette.button
                                                border.width: 1
                                                border.color: root.palette.mid
                                                Label {
                                                    anchors.centerIn: parent
                                                    width: parent.width - 8
                                                    objectName: "bindingKeycap"
                                                    text: root.keycapLabel(bindingCard.modelData.key)
                                                    color: root.palette.buttonText
                                                    font.pixelSize: 10
                                                    font.weight: Font.DemiBold
                                                    horizontalAlignment: Text.AlignHCenter
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            ColumnLayout {
                                                Layout.fillWidth: true
                                                Layout.minimumWidth: 0
                                                spacing: 2
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: bindingCard.modelData.description
                                                    color: root.palette.text
                                                    font.pixelSize: 13
                                                    font.weight: Font.Medium
                                                    elide: Text.ElideRight
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: root.listValue(bindingCard.modelData.modifiers).join(" + ") + (bindingCard.modelData.submap ? " · " + bindingCard.modelData.submap : "")
                                                    color: root.palette.placeholderText
                                                    font.pixelSize: 10
                                                    elide: Text.ElideRight
                                                }
                                                Label {
                                                    Layout.fillWidth: true
                                                    text: {
                                                        const origin = root.bindingOrigin(bindingCard.modelData);
                                                        if (origin === "default")
                                                            return qsTr("Shipped default");
                                                        if (origin === "override")
                                                            return qsTr("User override");
                                                        if (origin === "disabled")
                                                            return qsTr("Default disabled by user");
                                                        return qsTr("Custom shortcut");
                                                    }
                                                    color: root.bindingOrigin(bindingCard.modelData) === "default" ? root.palette.placeholderText : root.palette.highlight
                                                    font.pixelSize: 9
                                                    font.weight: Font.DemiBold
                                                    elide: Text.ElideRight
                                                }
                                            }

                                            ShellToolButton {
                                                text: "↑"
                                                enabled: root.controlsEnabled && !root.bindingViewFiltered && root.canMoveBinding(bindingCard.modelData.id) && bindingCard.draftIndex > 0 && root.canMoveBinding(root.draftBindings[bindingCard.draftIndex - 1].id)
                                                Accessible.name: qsTr("Move shortcut earlier")
                                                onClicked: root.moveBinding(bindingCard.modelData.id, -1)
                                            }
                                            ShellToolButton {
                                                text: "↓"
                                                enabled: root.controlsEnabled && !root.bindingViewFiltered && root.canMoveBinding(bindingCard.modelData.id) && bindingCard.draftIndex < root.draftBindings.length - 1 && root.canMoveBinding(root.draftBindings[bindingCard.draftIndex + 1].id)
                                                Accessible.name: qsTr("Move shortcut later")
                                                onClicked: root.moveBinding(bindingCard.modelData.id, 1)
                                            }
                                        }

                                        MouseArea {
                                            id: bindingSelection
                                            anchors.fill: parent
                                            anchors.rightMargin: 82
                                            hoverEnabled: ControlMetrics.precise
                                            cursorShape: Qt.PointingHandCursor
                                            onClicked: root.selectedBindingId = bindingCard.modelData.id
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SettingsScrollView {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        visible: root.selectedBinding !== null
                        contentWidth: availableWidth
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                        BindingEditor {
                            objectName: "bindingEditor"
                            width: parent.width
                            binding: root.selectedBinding
                            supportsHyprland057: root.supportsHyprland057
                            submaps: root.draftSubmaps
                            actions: root.bindingActions
                            controlsEnabled: root.controlsEnabled
                            issue: root.selectedBindingIssue()
                            bindingOrigin: root.selectedBindingOrigin
                            canReset: root.selectedBindingCanReset
                            onRecordModified: record => root.replaceBinding(record)
                            onCloseRequested: root.selectedBindingId = ""
                            onRemoveRequested: id => root.removeBinding(id)
                            onResetRequested: id => root.resetBinding(id)
                        }
                    }
                }
            }

            Item {
                ColumnLayout {
                    anchors.fill: parent
                    spacing: 10

                    SettingsScrollView {
                        objectName: "submapsScrollView"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        contentWidth: availableWidth
                        clip: true
                        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

                        ColumnLayout {
                            width: parent.width
                            spacing: 10

                            RowLayout {
                                Layout.fillWidth: true
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 2
                                    Label {
                                        text: qsTr("Modal shortcut layers")
                                        color: root.palette.text
                                        font.pixelSize: 16
                                        font.weight: Font.DemiBold
                                    }
                                    Label {
                                        Layout.fillWidth: true
                                        text: qsTr("A submap activates a named set of shortcuts. Stay in submap keeps the mode active; Global or a named Reset target leaves it after an ordinary action. Keep an explicit exit shortcut.")
                                        color: root.palette.placeholderText
                                        font.pixelSize: 12
                                        wrapMode: Text.Wrap
                                    }
                                }
                                ShellButton {
                                    objectName: "addSubmapButton"
                                    implicitHeight: 44
                                    text: qsTr("Add Submap")
                                    enabled: root.controlsEnabled
                                    onClicked: root.addSubmap()
                                }
                            }

                            Label {
                                Layout.fillWidth: true
                                visible: root.draftSubmaps.length === 0
                                text: qsTr("No submaps yet. Global shortcuts remain active without one.")
                                color: root.palette.placeholderText
                                font.pixelSize: 13
                                horizontalAlignment: Text.AlignHCenter
                                topPadding: 30
                            }

                            Repeater {
                                model: root.draftSubmaps

                                delegate: Rectangle {
                                    id: submapCard
                                    required property int index
                                    required property var modelData
                                    objectName: "submapCard" + submapCard.index
                                    readonly property var resetValues: ["", "reset"].concat(root.draftSubmaps.filter(record => record.id !== submapCard.modelData.id).map(record => record.name))
                                    readonly property var resetNames: [qsTr("Stay in submap"), qsTr("Global")].concat(root.draftSubmaps.filter(record => record.id !== submapCard.modelData.id).map(record => record.name))

                                    Layout.fillWidth: true
                                    implicitHeight: submapContent.implicitHeight + 22
                                    radius: 14
                                    color: root.palette.base
                                    border.width: 1
                                    border.color: root.palette.mid

                                    ColumnLayout {
                                        id: submapContent
                                        anchors {
                                            fill: parent
                                            margins: 11
                                        }
                                        spacing: 10

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Rectangle {
                                                Layout.preferredWidth: 42
                                                Layout.preferredHeight: 42
                                                radius: 12
                                                color: Qt.rgba(root.palette.highlight.r, root.palette.highlight.g, root.palette.highlight.b, 0.14)
                                                Label {
                                                    anchors.centerIn: parent
                                                    text: "⌘"
                                                    color: root.palette.highlight
                                                    font.pixelSize: 20
                                                }
                                            }
                                            ShellTextField {
                                                objectName: "submapName" + submapCard.index
                                                Layout.fillWidth: true
                                                implicitHeight: 44
                                                text: submapCard.modelData.name
                                                enabled: root.controlsEnabled
                                                placeholderText: qsTr("Submap name")
                                                Accessible.name: qsTr("Submap name")
                                                onEditingFinished: {
                                                    if (!root.modifySubmap(submapCard.modelData.id, "name", text.trim()))
                                                        text = submapCard.modelData.name;
                                                }
                                            }
                                            ShellSwitch {
                                                checked: submapCard.modelData.enabled === true
                                                enabled: root.controlsEnabled
                                                text: checked ? qsTr("Enabled") : qsTr("Disabled")
                                                onClicked: root.modifySubmap(submapCard.modelData.id, "enabled", checked)
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Label {
                                                text: qsTr("Reset target")
                                                color: root.palette.text
                                                font.pixelSize: 13
                                                font.weight: Font.Medium
                                            }
                                            ShellComboBox {
                                                objectName: "submapResetTarget" + submapCard.index
                                                Layout.fillWidth: true
                                                implicitHeight: 44
                                                model: submapCard.resetNames
                                                currentIndex: {
                                                    return submapCard.resetValues.indexOf(submapCard.modelData.reset);
                                                }
                                                enabled: root.controlsEnabled
                                                Accessible.name: qsTr("Reset target for %1").arg(submapCard.modelData.name)
                                                onActivated: index => {
                                                    if (index >= 0 && index < submapCard.resetValues.length)
                                                        root.modifySubmap(submapCard.modelData.id, "reset", submapCard.resetValues[index]);
                                                }
                                            }
                                        }

                                        RowLayout {
                                            Layout.fillWidth: true
                                            spacing: 10
                                            Item { Layout.fillWidth: true }
                                            ShellToolButton {
                                                implicitWidth: 44
                                                implicitHeight: 44
                                                text: "↑"
                                                enabled: root.controlsEnabled && submapCard.index > 0
                                                onClicked: root.moveSubmap(submapCard.modelData.id, -1)
                                            }
                                            ShellToolButton {
                                                implicitWidth: 44
                                                implicitHeight: 44
                                                text: "↓"
                                                enabled: root.controlsEnabled && submapCard.index < root.draftSubmaps.length - 1
                                                onClicked: root.moveSubmap(submapCard.modelData.id, 1)
                                            }
                                            ShellButton {
                                                objectName: "removeSubmap" + submapCard.index
                                                implicitHeight: 44
                                                text: qsTr("Remove")
                                                enabled: root.controlsEnabled && root.submapRemovalIssue(submapCard.modelData.id).length === 0
                                                onClicked: root.removeSubmap(submapCard.modelData.id)
                                            }
                                        }

                                        Label {
                                            objectName: "submapRemovalHint" + submapCard.index
                                            Layout.fillWidth: true
                                            visible: text.length > 0
                                            text: root.submapRemovalIssue(submapCard.modelData.id)
                                            color: root.palette.placeholderText
                                            font.pixelSize: 12
                                            wrapMode: Text.Wrap
                                            textFormat: Text.PlainText
                                            Accessible.name: text
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: saveRow.implicitHeight + 18
            radius: 14
            color: root.palette.base
            border.width: 1
            border.color: root.palette.mid

            RowLayout {
                id: saveRow
                anchors {
                    fill: parent
                    margins: 9
                }
                spacing: 10

                Label {
                    Layout.fillWidth: true
                    text: root.draftDirty ? qsTr("Ordered shortcut draft has unsaved changes") : qsTr("Shortcuts match the saved desired state")
                    color: root.draftDirty ? root.palette.text : root.palette.placeholderText
                    font.pixelSize: 12
                    wrapMode: Text.Wrap
                }

                ShellButton {
                    objectName: "discardBindingsButton"
                    implicitHeight: 44
                    visible: root.draftDirty
                    text: qsTr("Discard")
                    enabled: !root.busy
                    onClicked: root.synchronizeProjection(true)
                }

                ShellButton {
                    objectName: "saveBindingsButton"
                    implicitHeight: 44
                    text: root.busy && root.busyOperation === "bindings-save" ? qsTr("Saving…") : qsTr("Save Shortcuts")
                    highlighted: true
                    enabled: root.saveEnabled
                    onClicked: {
                        if (root.saveEnabled)
                            root.saveRequested(root.persistedBindings(root.draftBindings), root.clone(root.draftSubmaps));
                    }
                }
            }
        }
    }

    CompositorRecoveryDialog {
        id: bindingsRecoveryDialog
        objectName: "bindingsRecoveryDialog"
        recoveryAvailable: root.recoveryEnabled
        operationBusy: root.busy || root.sharedMutationBusy
        busyOperation: root.busyOperation
        settingsAreaName: qsTr("Shortcuts")
        warningObjectName: "bindingsRecoveryWarning"
        cancelObjectName: "cancelBindingsRecoveryButton"
        confirmObjectName: "confirmBindingsRecoveryButton"
        onRecoveryRequested: {
            if (root.recoveryEnabled)
                root.recoveryRequested();
        }
    }
}
