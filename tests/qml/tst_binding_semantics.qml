import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    name: "BindingSemantics"
    when: windowShown

    Component {
        id: fixture
        Window {
            width: 980
            height: 900
            visible: true
            property alias page: page
            property alias saveSpy: saveSpy
            property alias retrySpy: retrySpy
            property alias recoverySpy: recoverySpy
            Settings.BindingsPage {
                id: page
                anchors.fill: parent
            }
            SignalSpy { id: saveSpy; target: page; signalName: "saveRequested" }
            SignalSpy { id: retrySpy; target: page; signalName: "retryApplyRequested" }
            SignalSpy { id: recoverySpy; target: page; signalName: "recoveryRequested" }
        }
    }

    function binding(page, id, key, scope, target) {
        return {
            id, key, submap: scope || "", modifiers: [], enabled: true,
            description: "Test shortcut " + id, options: page.defaultOptions(),
            actionType: "dispatcher", action: target === undefined ? "window.close" : "submap",
            arguments: target === undefined ? {} : { name: target }
        };
    }

    function submap(name, reset, enabled) {
        return { id: "submap." + name, name, reset: reset || "", enabled: enabled !== false };
    }

    function brightnessKeys(page) {
        return ["Up", "Down"].map(direction => Object.assign(
            binding(page, "hyprshelld.power.brightness-" + direction.toLowerCase(), "XF86MonBrightness" + direction, ""),
            { actionType: "hyprshelld", action: "hyprshelld.display.brightness" + direction }));
    }

    function test_readOnlyShortcutsDistinguishSavedBindingsFromLiveKeys() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "saved", "F1")], [], [binding(page, "default", "F2")]);
        page.managementState = "unmanaged";
        const status = findChild(page, "bindingsStatusMessage");
        verify(status.text.includes("takeover"));
        page.writable = false;
        page.retryApplyAvailable = true;
        page.recoveryAvailable = true;
        verify(status.visible && status.text.includes("read-only"));
        verify(status.text.includes("active Hyprland shortcuts"));
        verify(!status.text.includes("takeover"));
        compare(page.visibleBindings.length, 2);
        page.bindingSearchText = "F1";
        compare(page.visibleBindings.length, 1);
        compare(page.visibleBindings[0].id, "saved");
        verify(!findChild(page, "addBindingButton").enabled);
        verify(!findChild(page, "retryApplyBindingsButton").visible);
        verify(!findChild(page, "recoverBindingsButton").visible);
        verify(!findChild(page, "saveBindingsButton").enabled);
        verify(findChild(page, "refreshBindingsButton").enabled);
        compare(window.saveSpy.count, 0);
    }

    function test_closeShortcutUpdateWarningPreservesOtherErrorsAndControls() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [], []);
        page.shortcutUpdateFailed = true;
        const status = findChild(page, "bindingsStatusMessage");
        verify(status.visible && status.text.includes("Super+Q"));
        verify(status.text.includes("force quit"));
        verify(status.text.includes("retry at sign-in"));
        verify(status.text.includes("failed reload"));
        verify(findChild(page, "addBindingButton").enabled);
        page.sessionConfigurationState = "observed-at-startup";
        verify(status.text.includes("Super+Q"));
        page.sharedErrorMessage = "Another shortcut error";
        compare(status.text, page.sharedErrorMessage);
        page.sharedErrorMessage = "";
        page.sessionConfigurationState = "verified-reload";
        page.shortcutUpdateFailed = false;
        compare(status.text, "");
        compare(window.saveSpy.count, 0);
    }

    function test_addBrightnessKeysEditsTheDraftOnce() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [], []);
        const keys = brightnessKeys(page);
        page.brightnessKeyBindings = keys;
        page.bindingActions = page.bindingActions.concat(keys.map(record =>
            ({ id: record.action, actionType: record.actionType, runtimeAvailable: true })));
        const add = findChild(page, "addBrightnessKeysButton");
        verify(add.visible);
        add.clicked();
        compare(page.persistedBindings(page.draftBindings), keys);
        compare(window.saveSpy.count, 0);
        verify(!add.visible && page.saveEnabled);
        page.addBrightnessKeys();
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.signalArguments[0][0], keys);
        page.bindings = window.saveSpy.signalArguments[0][0];
        verify(!page.draftDirty && !page.externalChangeWhileEditing);
        page.bindings = [keys[1]];
        compare(page.draftBindings.length, 1);
        verify(!page.draftDirty && add.visible);
    }

    function test_addBrightnessKeysRespectsSavedChoices_data() {
        return [{ tag: "disabled key", edit: {enabled: false} },
                { tag: "remapped action", edit: {key: "F9", actionType: "hyprshelld", action: "hyprshelld.display.brightnessUp"} },
                { tag: "remapped global", edit: {key: "F10", action: "global", arguments: {name: "hyprshelld:brightness-up"}} },
                { tag: "physical keycode", edit: {key: "code:233"} }];
    }

    function test_addBrightnessKeysRespectsSavedChoices(data) {
        const page = createTemporaryObject(fixture, this).page;
        const existing = Object.assign(binding(page, "my-choice", "XF86MonBrightnessUp", ""), data.edit);
        configure(page, [existing], []);
        const keys = brightnessKeys(page);
        page.brightnessKeyBindings = keys;
        page.addBrightnessKeys();
        compare(page.persistedBindings(page.draftBindings), [existing, keys[1]]);
        verify(!findChild(page, "addBrightnessKeysButton").visible);
    }

    function configureMedia(page, records, maps) {
        configure(page, records, maps);
        const keys = [
            ["Play", "playPause", "play-pause"], ["Pause", "", "pause"], ["Prev", "previous"],
            ["Next", "next"], ["Stop", "", "stop"]
        ].map(([key, action, target]) => Object.assign(
            binding(page, "hyprshelld.media." + (target || action), "XF86Audio" + key, ""),
            action ? { actionType: "hyprshelld", action: "hyprshelld.media." + action }
                   : { action: "global", arguments: { name: "hyprshelld:media-" + target } }));
        page.bindingActions = page.bindingActions.concat(keys.filter(record => record.actionType === "hyprshelld")
            .map(record => ({ id: record.action, actionType: record.actionType, runtimeAvailable: true })));
        page.mediaKeyBindings = keys;
        return keys;
    }

    function test_addMediaKeysIsOptInAndDraftOnly() {
        const window = createTemporaryObject(fixture, this, { width: 423, height: 640 });
        const page = window.page;
        const keys = configureMedia(page, [], []);
        page.brightnessKeyBindings = brightnessKeys(page);
        const add = findChild(page, "addMediaKeysButton");
        const brightness = findChild(page, "addBrightnessKeysButton");
        page.managementState = "unmanaged";
        verify(!add.visible);
        page.addMediaKeys();
        page.managementState = "managed";
        verify(!page.draftDirty && add.visible && brightness.visible);
        verify(waitForRendering(page));
        for (const control of [add, brightness]) {
            const origin = control.mapToItem(page, 0, 0);
            verify(origin.x >= 0 && origin.x + control.width <= page.width);
            verify(control.height >= 44);
        }
        mouseClick(add);
        verify(!add.visible && brightness.visible && page.saveEnabled);
        verify(waitForRendering(page));
        const labels = ["Play", "Pause", "Prev", "Next", "Stop"];
        for (let i = 0; i < labels.length; ++i) {
            const card = findChild(page, "bindingCard" + i);
            const cap = findChild(card, "bindingKeycap");
            compare(cap.text, labels[i]);
            verify(!cap.truncated);
            verify(card.Accessible.name.includes(keys[i].key));
        }
        page.addMediaKeys();
        compare(page.persistedBindings(page.draftBindings), keys);
        compare(window.saveSpy.count, 0);
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.signalArguments[0][0], keys);
        page.bindings = window.saveSpy.signalArguments[0][0];
        verify(!add.visible && !page.draftDirty && !page.externalChangeWhileEditing);
    }

    function test_addMediaKeysRespectsSavedChoices_data() {
        return [
            { tag: "disabled", edit: { key: "xf86audioplay", enabled: false }, claimed: "Play" },
            { tag: "changed action and key", edit: { id: "hyprshelld.media.stop" }, claimed: "Stop" },
            { tag: "remapped action", edit: { actionType: "hyprshelld", action: "hyprshelld.media.previous" }, claimed: "Prev" },
            { tag: "explicit global", edit: { action: "global", arguments: { name: "hyprshelld:media-next" } }, claimed: "Next" },
            { tag: "remapped global", edit: { action: "global", arguments: { name: "hyprshelld:media-pause" } }, claimed: "Pause" },
            { tag: "other global", edit: { action: "global", arguments: { name: "another:action" } } },
            { tag: "modified", edit: { key: "XF86AudioStop", modifiers: ["alt"] } },
            { tag: "ignore modifiers", edit: { key: "XF86AudioStop", modifiers: ["alt"] }, options: { ignoreMods: true }, claimed: "Stop" },
            { tag: "submap", edit: { key: "XF86AudioPause", submap: "mode" } },
            { tag: "universal", edit: { key: "XF86AudioPause", submap: "mode" }, options: { submapUniversal: true }, claimed: "Pause" }
        ].concat([[171, "Next"], [172, "Play"], [173, "Prev"], [174, "Stop"],
                  [208, "Play"], [209, "Pause"], [215, "Play"]].map(([code, claimed]) => {
            const key = "code:" + code;
            return { tag: key, edit: { key }, claimed };
        }));
    }

    function test_addMediaKeysRespectsSavedChoices(data) {
        const page = createTemporaryObject(fixture, this).page;
        const existing = Object.assign(binding(page, "my-choice", "F9", ""), data.edit);
        Object.assign(existing.options, data.options || {});
        const keys = configureMedia(page, [existing], existing.submap ? [submap("mode")] : []);
        page.addMediaKeys();
        compare(page.persistedBindings(page.draftBindings), [existing].concat(keys.filter(
            record => record.key !== "XF86Audio" + data.claimed)));
        verify(!findChild(page, "addMediaKeysButton").visible);
        compare(page.draftIssue, "");
    }

    function test_editorPlaybackPresetsKeepManualGlobalActionsEditable() {
        const page = createTemporaryObject(fixture, this).page;
        const record = Object.assign(binding(page, "my-choice", "F9", ""), {
            action: "global", arguments: { name: "another:action" }
        });
        configureMedia(page, [record], []);
        page.selectedBindingId = record.id;
        const editor = findChild(page, "bindingEditor");
        const preset = findChild(editor, "bindingPlaybackTarget");
        verify(preset.visible && preset.enabled);
        compare(preset.currentIndex, -1);
        verify(!page.draftDirty);
        const names = ["play-pause", "play", "pause", "previous", "next", "stop"];
        for (let index = 0; index < names.length; ++index) {
            preset.activated(index);
            compare(page.selectedBinding.arguments, { name: "hyprshelld:media-" + names[index] });
            compare(page.selectedBinding.key, record.key);
            compare(preset.currentIndex, index);
            verify(page.saveEnabled);
        }
        editor.commitArguments(JSON.stringify(record.arguments));
        compare(preset.currentIndex, -1);
        verify(!page.draftDirty);
        editor.setActionType("hyprshelld");
        verify(!preset.visible);
    }

    function configure(page, records, maps, defaults) {
        page.serviceAvailable = true;
        page.writable = true;
        page.catalogAvailable = true;
        page.bindingsAvailable = true;
        page.bindingsProjectionAvailable = true;
        page.actionCatalogAvailable = true;
        page.sharedApplySafe = true;
        page.revisionToken = "12";
        page.managementState = "managed";
        page.applyState = "current";
        page.bindingActions = [
            { id: "window.close", actionType: "dispatcher", runtimeAvailable: true },
            { id: "submap", actionType: "dispatcher", runtimeAvailable: true },
            { id: "global", actionType: "dispatcher", runtimeAvailable: true },
            { id: "defaultApp.terminal", actionType: "defaultApp", runtimeAvailable: false,
                unavailableReason: "A default-application owner is not available." },
            { id: "hyprshelld.launcher", actionType: "hyprshelld", runtimeAvailable: true }
        ];
        page.defaultBindings = defaults || [];
        page.bindings = records || [];
        page.submaps = maps || [];
        page.synchronizeProjection(true);
    }

    function test_resetChoicesPreserveExactSavedMeaning_data() {
        return [
            { tag: "stay", reset: "", index: 0, label: "Stay in submap" },
            { tag: "global", reset: "reset", index: 1, label: "Global" },
            { tag: "named", reset: "other", index: 2, label: "other" }
        ];
    }

    function test_resetChoicesPreserveExactSavedMeaning(data) {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "first", "A", "mode"), binding(page, "second", "B", "other")],
            [submap("mode", data.reset), submap("other")]);
        page.currentTab = 1;
        const select = findChild(page, "submapResetTarget0");
        verify(select !== null);
        tryCompare(select, "currentIndex", data.index);
        compare(select.currentText, data.label);
        compare(page.draftSubmaps[0].reset, data.reset);
        compare(page.draftDirty, false);
        compare(page.draftIssue, "");
        select.activated(1);
        compare(page.draftSubmaps[0].reset, "reset");
        compare(page.draftIssue, "");
        if (data.reset !== "reset") {
            findChild(page, "saveBindingsButton").clicked();
            compare(window.saveSpy.count, 1);
            compare(window.saveSpy.signalArguments[0][1][0].reset, "reset");
        }
        findChild(page, "submapResetTarget0").activated(0);
        compare(page.draftSubmaps[0].reset, "");
        findChild(page, "submapResetTarget0").activated(2);
        compare(page.draftSubmaps[0].reset, "other");
    }

    function test_renameUpdatesEveryTypedReferenceWithoutChangingOrderOrGlobalScope() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const entry = binding(page, "entry", "R", "", "resize");
        const member = binding(page, "member", "Escape", "resize", "reset");
        const disabled = binding(page, "disabled", "F1", "", "resize");
        disabled.enabled = false;
        const unrelated = binding(page, "unrelated", "F2", "");
        unrelated.action = "global";
        unrelated.arguments = { name: "resize" };
        configure(page, [member, disabled, unrelated, binding(page, "other", "O", "other")],
            [submap("resize"), submap("other", "resize")], [entry]);
        const original = page.clone(page.draftBindings);
        verify(page.modifySubmap("submap.resize", "name", "resizing"));
        compare(page.draftIssue, "");
        compare(page.draftSubmaps.map(record => record.name), ["resizing", "other"]);
        compare(page.draftSubmaps[1].reset, "resizing");
        compare(page.draftBindings.map(record => record.id), original.map(record => record.id));
        compare(page.draftBindings[0].arguments.name, "resizing");
        compare(page.draftBindings[0].submap, "");
        compare(page.draftBindings[0]._bindingOrigin, "override");
        compare(page.draftBindings[1].submap, "resizing");
        compare(page.draftBindings[1].arguments.name, "reset");
        compare(page.draftBindings[2].arguments.name, "resizing");
        compare(page.draftBindings[2].enabled, false);
        compare(page.draftBindings[3], original[3]);
        compare(page.draftBindings[4], original[4]);
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.count, 1);
        const saved = window.saveSpy.signalArguments[0];
        compare(saved[0].length, 5);
        compare(saved[0][0].arguments.name, "resizing");
        page.bindings = saved[0];
        page.submaps = saved[1];
        page.synchronizeProjection(false);
        compare(page.draftDirty, false);
        compare(page.externalChangeWhileEditing, false);
    }

    function test_invalidRenameCannotRetargetGlobalBindings_data() {
        return [{ tag: "empty", name: "" }, { tag: "reserved", name: "reset" },
            { tag: "duplicate", name: "other" }, { tag: "nul", name: "bad\0name" }];
    }

    function test_invalidRenameCannotRetargetGlobalBindings(data) {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "member", "A", "mode"), binding(page, "global", "B", "")],
            [submap("mode"), submap("other", "", false)]);
        const original = page.clone(page.draftBindings);
        compare(page.modifySubmap("submap.mode", "name", data.name), false);
        compare(page.draftBindings, original);
        compare(page.draftSubmaps[0].name, "mode");
        compare(page.draftDirty, false);
        verify(page.statusMessage().includes("name was not changed"));
        verify(page.modifySubmap("submap.mode", "name", "new-mode"));
        compare(page.draftBindings[1], original[1]);
        compare(page.submapEditError, "");
    }

    function test_removeRequiresExplicitReferenceCleanup_data() {
        return ["member", "disabled-member", "entry", "disabled-entry", "reset-target"].map(kind => ({ tag: kind, kind }));
    }

    function test_removeRequiresExplicitReferenceCleanup(data) {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const record = binding(page, "reference", "A", data.kind.endsWith("member") ? "mode" : "", "reset");
        if (data.kind.endsWith("entry"))
            record.arguments.name = "mode";
        record.enabled = !data.kind.startsWith("disabled");
        configure(page, [record], [submap("mode", "", false), submap("other", data.kind === "reset-target" ? "mode" : "", false)]);
        page.currentTab = 1;
        const originalBindings = page.clone(page.draftBindings);
        const originalMaps = page.clone(page.draftSubmaps);
        verify(page.submapRemovalIssue("submap.mode").length > 0);
        compare(findChild(page, "removeSubmap0").enabled, false);
        page.removeSubmap("submap.mode");
        compare(page.draftBindings, originalBindings);
        compare(page.draftSubmaps, originalMaps);
        page.removeBinding("reference");
        page.modifySubmap("submap.other", "reset", "");
        compare(page.submapRemovalIssue("submap.mode"), "");
        page.removeSubmap("submap.mode");
        compare(page.draftSubmaps.map(item => item.name), ["other"]);
        compare(page.draftBindings.length, 0);
    }

    function test_submapValidationMatchesNativeConstraints_data() {
        return ["empty", "cycle", "disabled-reset", "missing-reset", "disabled-member", "missing-entry", "disabled-entry"].map(kind => ({ tag: kind, kind }));
    }

    function test_submapValidationMatchesNativeConstraints(data) {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const records = [binding(page, "member", "A", "mode"), binding(page, "other-member", "B", "other")];
        const maps = [submap("mode"), submap("other")];
        if (data.kind === "empty") records.splice(0, 1);
        if (data.kind === "cycle") { maps[0].reset = "other"; maps[1].reset = "mode"; }
        if (data.kind === "disabled-reset") { maps[0].reset = "other"; maps[1].enabled = false; records[1].enabled = false; }
        if (data.kind === "missing-reset") maps[0].reset = "absent";
        if (data.kind === "disabled-member") maps[0].enabled = false;
        if (data.kind === "missing-entry") records.push(binding(page, "entry", "E", "", "absent"));
        if (data.kind === "disabled-entry") { maps[1].enabled = false; records[1].enabled = false; records.push(binding(page, "entry", "E", "", "other")); }
        configure(page, records, maps);
        verify(page.draftIssue.length > 0, data.kind);
        page.modifySubmap("submap.mode", "name", "changed");
        compare(page.saveEnabled, false);
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.count, 0);
    }

    function test_unavailableActionCannotBeEnabledButDisabledRecordIsPreserved() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const record = binding(page, "terminal", "T", "");
        record.actionType = "defaultApp";
        record.action = "defaultApp.terminal";
        configure(page, [record], []);
        verify(page.draftIssue.includes("default-application owner"));
        record.enabled = false;
        page.replaceBinding(record);
        compare(page.draftIssue, "");
        compare(page.saveEnabled, true);
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.count, 1);
        compare(window.saveSpy.signalArguments[0][0][0], record);
    }

    function test_editorLabelsUnavailableActionsAllowsDisablingAndKeepsLauncherUsable() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const record = binding(page, "terminal", "T", "");
        record.actionType = "defaultApp";
        record.action = "defaultApp.terminal";
        configure(page, [record], []);
        page.selectedBindingId = record.id;
        const editor = findChild(page, "bindingEditor");
        verify(editor !== null);
        const enabled = findChild(editor, "bindingEnabledSwitch");
        const choices = findChild(editor, "bindingActionControl");
        const hint = findChild(editor, "bindingActionUnavailableHint");
        verify(enabled !== null);
        verify(choices !== null);
        verify(hint !== null);
        verify(choices.currentText.includes("unavailable"));
        verify(hint.text.includes("default-application owner"));
        compare(enabled.checked, true);
        compare(enabled.enabled, true);
        verify(waitForRendering(page));
        mouseClick(enabled);
        compare(page.selectedBinding.enabled, false);
        compare(enabled.checked, false);
        compare(enabled.enabled, false);
        compare(page.draftIssue, "");
        editor.setActionType("hyprshelld");
        compare(page.selectedBinding.action, "hyprshelld.launcher");
        compare(enabled.enabled, true);
        verify(!choices.currentText.includes("unavailable"));
        compare(hint.visible, false);
        mouseClick(enabled);
        compare(page.selectedBinding.enabled, true);
        compare(page.draftIssue, "");
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.count, 1);
        compare(window.saveSpy.signalArguments[0][0][0].action, "hyprshelld.launcher");
        compare(window.saveSpy.signalArguments[0][0][0].enabled, true);
    }

    // QML exposes native lists (including QStringList modifiers) as sequences,
    // unlike the plain JavaScript arrays in most editor fixtures.
    property list<string> nativeModifiers: ["super"]

    function test_onlyEditedDefaultIsSavedAndAcknowledged() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const defaults = ["space", "q"].map(key => Object.assign(
            binding(page, "default." + key, key), { modifiers: nativeModifiers }));
        const custom = binding(page, "custom", "F9");
        configure(page, [custom], [], defaults);
        compare(page.persistedBindings(page.draftBindings), [custom]);
        const draft = page.clone(page.draftBindings[0]);
        draft.key = "y";
        page.replaceBinding(draft);
        findChild(page, "saveBindingsButton").clicked();
        compare(window.saveSpy.count, 1);
        const saved = window.saveSpy.signalArguments[0][0];
        compare(saved.length, 2);
        compare(saved[0].key, "y");
        compare(saved[1], custom);
        page.bindings = saved;
        verify(!page.externalChangeWhileEditing && !page.draftDirty);
        page.resetBinding(draft.id);
        compare(page.persistedBindings(page.draftBindings), [custom]);
        page.bindings = [custom];
        verify(!page.externalChangeWhileEditing && !page.draftDirty);
        compare(page.draftBindings[0]._bindingOrigin, "default");
    }

    function test_redundantOverridesRemainDefaults() {
        const page = createTemporaryObject(fixture, this).page;
        const baseline = binding(page, "original", "q");
        const disabled = binding(page, "disabled", "w");
        configure(page, [baseline, Object.assign({}, disabled, {enabled: false})],
            [], [baseline, disabled]);
        compare(page.draftBindings[0]._bindingOrigin, "default");
        compare(page.draftBindings[1]._bindingOrigin, "disabled");
        const records = page.persistedBindings(page.draftBindings);
        compare(records.length, 1);
        compare(records[0].id, "disabled");
        compare(records[0].enabled, false);
        verify(!page.draftDirty);
    }

    function test_doneReturnsToListWithoutWriting_data() {
        return [{tag: "wide", width: 1000, writable: true},
                {tag: "narrow-read-only", width: 580, writable: false}];
    }

    function test_doneReturnsToListWithoutWriting(data) {
        const window = createTemporaryObject(fixture, this, {width: data.width});
        const page = window.page;
        configure(page, [binding(page, "one", "q")], []);
        page.selectedBindingId = "one";
        page.writable = data.writable;
        const done = findChild(page, "bindingDoneButton");
        verify(done.visible && done.enabled);
        done.clicked();
        compare(page.selectedBindingId, "");
        verify(findChild(page, "bindingCard0").visible);
        compare(window.saveSpy.count, 0);
    }

    function test_editKeyWithoutLeavingField() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "one", "F1"), binding(page, "two", "F2")], []);
        page.selectedBindingId = "one";
        window.requestActivate();
        const field = findChild(page, "bindingKeyField");
        verify(field !== null);
        verify(waitForRendering(page));
        mouseClick(field);
        field.forceActiveFocus();
        tryCompare(field, "activeFocus", true);
        keyClick(Qt.Key_A, Qt.ControlModifier);
        keyClick("F");
        keyClick("1");
        keyClick("3");
        compare(field.text, "F13");
        compare(page.selectedBinding.key, "F13");
        verify(page.saveEnabled);
        page.selectedBindingId = "two";
        compare(field.text, "F2");
        compare(page.bindingById("one").key, "F13");
        page.selectedBindingId = "one";
        compare(field.text, "F13");
        findChild(page, "discardBindingsButton").clicked();
        compare(field.text, "F1");
        verify(!page.draftDirty);
        compare(window.saveSpy.count, 0);
    }

    function test_saveErrorAndRefreshAreNotReportedAsConflicts() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        const shipped = binding(page, "launcher", "space");
        configure(page, [], [], [shipped]);
        page.selectedBindingId = shipped.id;
        const draft = page.clone(page.selectedBinding);
        draft.key = "y";
        page.replaceBinding(draft);
        page.bindingsErrorMessage = "Invalid binding key";
        page.desiredStaged = true;
        const status = findChild(page, "bindingsStatusMessage");
        verify(status.text.includes(page.bindingsErrorMessage));
        page.bindingsErrorMessage = "";
        page.busy = true;
        page.busyOperation = "bindings-save";
        page.bindingsAvailable = false;
        page.bindingsProjectionAvailable = false;
        page.actionCatalogAvailable = false;
        page.defaultBindings = [];
        page.bindingActions = [];
        verify(!page.externalChangeWhileEditing);
        verify(!status.text.includes("does not select"));
        compare(page.selectedBinding.key, "y");
        page.defaultBindings = [shipped];
        page.bindingActions = [{id: "window.close", actionType: "dispatcher", runtimeAvailable: true}];
        page.actionCatalogAvailable = true;
        page.bindings = [page.plainBinding(draft)];
        page.bindingsProjectionAvailable = true;
        page.bindingsAvailable = true;
        page.busy = false;
        verify(!page.externalChangeWhileEditing && !page.draftDirty);
        verify(status.text.includes("next sign-in"));
        page.replaceBinding(Object.assign({}, page.selectedBinding, {key: "z"}));
        page.bindings = [Object.assign({}, page.plainBinding(draft), {key: "v"})];
        verify(page.externalChangeWhileEditing && !page.saveEnabled);
    }

    function test_retryWhileNewEditsAreBlocked() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "close", "q")], []);
        enableRecovery(page);
        page.bindingsAvailable = false;
        verify(!page.controlsEnabled);
        const button = findChild(page, "retryApplyBindingsButton");
        verify(button.enabled);
        button.clicked();
        compare(window.retrySpy.count, 1);
        page.bindingsProjectionAvailable = false;
        verify(!button.enabled);
    }

    function enableRecovery(page) {
        page.applyState = "retained";
        page.requiredActivation = "restart";
        page.retryApplyAvailable = true;
        page.recoveryAvailable = true;
    }

    function test_retryGatesNeverSubmitStaleDirtyOrUnavailableWork_data() {
        return [
            { tag: "ready", field: "busy", value: false, allowed: true },
            { tag: "busy", field: "busy", value: true },
            { tag: "shared-busy", field: "sharedMutationBusy", value: true },
            { tag: "sync-unsafe", field: "sharedApplySafe", value: false },
            { tag: "unavailable", field: "serviceAvailable", value: false },
            { tag: "read-only", field: "writable", value: false },
            { tag: "conflict", field: "externalChangeWhileEditing", value: true },
            { tag: "display-test", field: "confirmationState", value: "confirming" },
            { tag: "already-staged", field: "desiredStaged", value: true },
            { tag: "not-offered", field: "retryApplyAvailable", value: false },
            { tag: "dirty", field: "draftDirty", value: true }
        ];
    }

    function test_retryGatesNeverSubmitStaleDirtyOrUnavailableWork(data) {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "close", "Q", "")], []);
        enableRecovery(page);
        if (data.field === "draftDirty") {
            const edited = page.clone(page.draftBindings[0]);
            edited.description = "Changed description";
            page.replaceBinding(edited);
        } else {
            page[data.field] = data.value;
        }
        const button = findChild(page, "retryApplyBindingsButton");
        compare(button.enabled, data.allowed === true);
        button.clicked();
        compare(window.retrySpy.count, data.allowed ? 1 : 0);
        compare(window.saveSpy.count, 0);
    }

    function test_recoveryIsCancelFirstAndRechecksAuthority() {
        const window = createTemporaryObject(fixture, this);
        const page = window.page;
        configure(page, [binding(page, "close", "Q", "")], []);
        enableRecovery(page);
        const button = findChild(page, "recoverBindingsButton");
        const dialog = findChild(page, "bindingsRecoveryDialog");
        const cancel = findChild(page, "cancelBindingsRecoveryButton");
        const confirm = findChild(page, "confirmBindingsRecoveryButton");
        verify(waitForRendering(page));
        mouseClick(button);
        tryCompare(dialog, "opened", true);
        tryCompare(cancel, "activeFocus", true);
        verify(findChild(page, "bindingsRecoveryWarning").text.includes("every pending compositor setting"));
        cancel.clicked();
        tryCompare(dialog, "opened", false);
        compare(window.recoverySpy.count, 0);
        button.clicked();
        tryCompare(dialog, "opened", true);
        page.serviceAvailable = false;
        tryCompare(dialog, "opened", false);
        confirm.clicked();
        compare(window.recoverySpy.count, 0);
        page.serviceAvailable = true;
        button.clicked();
        tryCompare(dialog, "opened", true);
        confirm.clicked();
        confirm.clicked();
        compare(window.recoverySpy.count, 1);
        compare(window.saveSpy.count, 0);
    }

    function test_compactStatusAndSubmapControlsRemainWithinWindow() {
        const window = createTemporaryObject(fixture, this, { width: 423, height: 480 });
        const page = window.page;
        configure(page, [binding(page, "member", "Q", "mode")], [submap("mode")]);
        page.currentTab = 1;
        wait(20);
        for (const name of ["submapResetTarget0", "removeSubmap0"]) {
            const control = findChild(page, name);
            verify(control !== null);
            const origin = control.mapToItem(page, 0, 0);
            verify(origin.x >= 0 && origin.x + control.width <= page.width, name);
            verify(control.height >= 44, name);
        }
        enableRecovery(page);
        wait(20);
        const scroll = findChild(page, "submapsScrollView");
        verify(scroll.height >= 100, "Submap editor retains a usable scroll viewport");
        for (const name of ["retryApplyBindingsButton", "recoverBindingsButton", "saveBindingsButton"]) {
            const control = findChild(page, name);
            const origin = control.mapToItem(page, 0, 0);
            verify(origin.x >= 0 && origin.x + control.width <= page.width, name);
            verify(origin.y >= 0 && origin.y + control.height <= page.height, name);
            verify(control.height >= 44, name);
        }
        const reset = findChild(page, "submapResetTarget0");
        const flickable = scroll.contentItem;
        flickable.contentY = reset.mapToItem(flickable.contentItem, 0, 0).y;
        wait(20);
        const position = reset.mapToItem(scroll, 0, 0);
        verify(position.y >= 0 && position.y + reset.height <= scroll.height);
    }
}
