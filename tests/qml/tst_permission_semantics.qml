import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    name: "PermissionTargetSemantics"
    when: windowShown

    Component {
        id: pageComponent

        Window {
            width: 820
            height: 1000
            visible: true

            property alias page: permissionsPage
            property alias saveSpy: permissionsSaveSpy

            Settings.PermissionsPage {
                id: permissionsPage
                anchors.fill: parent
                serviceAvailable: true
                writable: true
                catalogAvailable: true
                permissionsAvailable: true
                permissionsProjectionAvailable: true
                sharedApplySafe: true
                revisionToken: "7"
                loadState: "normal"
                managementState: "managed"
                applyState: "current"
            }

            SignalSpy {
                id: permissionsSaveSpy
                target: permissionsPage
                signalName: "saveRequested"
            }
        }
    }

    Component {
        id: enforcementComponent

        Window {
            width: 423
            height: 650
            visible: true

            property alias row: enforcementRow
            property alias editSpy: enforcementEditSpy

            Settings.HyprlandOptionRow {
                id: enforcementRow
                width: parent.width
                height: implicitHeight
                definition: ({
                    id: "hyprland.ecosystem.enforce_permissions",
                    path: "ecosystem:enforce_permissions",
                    module: "ecosystem",
                    type: "boolean",
                    control: "toggle",
                    defaultValue: false,
                    uiTier: "expert",
                    applyMode: "restart",
                    risk: "caution",
                    writable: true
                })
                settingValue: false
            }

            SignalSpy {
                id: enforcementEditSpy
                target: enforcementRow
                signalName: "valueEdited"
            }
        }
    }

    function setupPage(type, pattern) {
        const window = createTemporaryObject(pageComponent, this);
        verify(window !== null);
        window.page.permissions = [{
            id: "permission.target",
            binary: pattern || "^retained\\.target$",
            type: type,
            mode: "ask"
        }];
        window.page.synchronizeDraft();
        window.page.openPermission("permission.target");
        tryCompare(window.page, "editorActive", true);
        wait(0);
        return window;
    }

    function targetRows() {
        return [
            { tag: "screen-capture", type: "screencopy", label: "Executable path pattern (RE2)", example: "^/usr/bin/example$", help: "complete executable path", issue: "executable-path" },
            { tag: "cursor-position", type: "cursorpos", label: "Executable path pattern (RE2)", example: "^/usr/bin/example$", help: "complete executable path", issue: "executable-path" },
            { tag: "input-capture", type: "input-capture", label: "Executable path pattern (RE2)", example: "^/usr/bin/example$", help: "complete executable path", issue: "executable-path" },
            { tag: "plugin", type: "plugin", label: "Plugin or loader path pattern (RE2)", example: "^/path/to/example\\.so$", help: "loader's executable path", issue: "plugin or loader path" },
            { tag: "keyboard", type: "keyboard", label: "Keyboard name pattern (RE2)", example: "^example-keyboard$", help: "not an application path", issue: "keyboard-name" }
        ];
    }

    function test_promptWarningPreservesPolicy_data() {
        return [
            { tag: "ask", mode: "ask" },
            { tag: "allow", mode: "allow" },
            { tag: "deny", mode: "deny" }
        ];
    }

    function test_promptWarningPreservesPolicy(data) {
        const window = setupPage("screencopy");
        window.width = 423;
        window.height = 480;
        const page = window.page;
        page.permissions = [{
            id: "permission.target", binary: "^retained\\.target$",
            type: "screencopy", mode: data.mode
        }];
        page.synchronizeDraft();
        wait(0);
        const warning = findChild(page, "permissionPromptSafetyWarning");
        verify(warning !== null);
        verify(warning.visible);
        verify(warning.text.includes("hyprland-guiutils"));
        verify(warning.text.includes("installation alone does not verify"));
        verify(warning.text.includes("can crash"));
        compare(warning.Accessible.name, warning.text);
        verify(warning.width > 100 && warning.width < window.width);
        verify(warning.height >= warning.contentHeight);
        compare(page.draftPermissions[0].mode, data.mode);
        compare(page.draftDirty, false);
        compare(window.saveSpy.count, 0);
        if (data.mode === "ask")
            verify(page.permissionRisk(page.draftPermissions[0]).includes("can crash"));
    }

    function test_enforcementWarningIsVisibleWithoutChangingValue() {
        const window = createTemporaryObject(enforcementComponent, this);
        verify(window !== null);
        wait(0);
        const row = window.row;
        const warning = findChild(row, "permissionEnforcementSafetyWarning");
        verify(warning !== null);
        verify(warning.visible);
        verify(warning.text.includes("can crash"));
        verify(warning.text.includes("does not verify a working prompt"));
        compare(warning.Accessible.name, warning.text);
        verify(warning.height >= warning.contentHeight);
        compare(row.settingValue, false);
        row.settingValue = true;
        wait(0);
        verify(warning.visible);
        compare(row.settingValue, true);
        compare(window.editSpy.count, 0);
        const other = JSON.parse(JSON.stringify(row.definition));
        other.id = "hyprland.ecosystem.no_update_news";
        row.definition = other;
        tryCompare(warning, "visible", false);
        compare(window.editSpy.count, 0);
    }

    function test_targetControls_data() {
        return targetRows();
    }

    function test_targetControls(data) {
        const window = setupPage(data.type);
        const page = window.page;
        const label = findChild(page, "permissionTargetLabel0");
        const field = findChild(page, "permissionBinaryField0");
        const help = findChild(page, "permissionTargetHelp0");
        verify(label !== null);
        verify(field !== null);
        verify(help !== null);
        compare(label.text, data.label);
        compare(field.Accessible.name, data.label);
        compare(field.Accessible.description, help.text);
        compare(field.placeholderText, data.example);
        verify(help.text.indexOf(data.help) >= 0, help.text);
        compare(field.text, "^retained\\.target$");
        compare(page.draftDirty, false);
        compare(window.saveSpy.count, 0);
    }

    function test_capabilityChangesPreservePatternAndSavedShape() {
        const pattern = "^exact\\.target-[0-9]+$";
        const window = setupPage("screencopy", pattern);
        const page = window.page;
        for (const data of targetRows()) {
            const select = findChild(page, "permissionTypeSelect0");
            verify(select !== null);
            select.activated(page.permissionTypes.indexOf(data.type));
            wait(0);
            const field = findChild(page, "permissionBinaryField0");
            compare(field.text, pattern);
            compare(field.Accessible.name, data.label);
            compare(field.placeholderText, data.example);
            compare(page.draftPermissions[0].type, data.type);
            compare(page.draftPermissions[0].id, "permission.target");
            compare(page.draftPermissions[0].mode, "ask");
            compare(Object.keys(page.draftPermissions[0]).sort().join(","), "binary,id,mode,type");
            compare(page.draftValid, true);
            compare(window.saveSpy.count, 0);
        }

        const field = findChild(page, "permissionBinaryField0");
        field.text = "^new-keyboard$";
        field.textEdited();
        wait(0);
        compare(page.draftPermissions[0].binary, "^new-keyboard$");
        compare(page.permissionExample(page.draftPermissions[0]),
            "hl.permission(\"^new-keyboard$\", \"keyboard\", \"ask\")");
        const save = findChild(page, "savePermissionsButton");
        verify(save.enabled);
        save.clicked();
        compare(window.saveSpy.count, 1);
        compare(JSON.stringify(window.saveSpy.signalArguments[0][0]),
            JSON.stringify([{ id: "permission.target", binary: "^new-keyboard$", type: "keyboard", mode: "ask" }]));
        compare(page.permissions[0].binary, pattern);
        compare(page.permissions[0].type, "screencopy");
    }

    function test_invalidPatternHelp_data() {
        return targetRows();
    }

    function test_invalidPatternHelp(data) {
        const window = setupPage(data.type);
        const page = window.page;
        const field = findChild(page, "permissionBinaryField0");
        field.text = "";
        field.textEdited();
        wait(0);
        compare(page.draftValid, false);
        compare(page.saveEnabled, false);
        const issue = findChild(page, "permissionEditorIssue0");
        verify(issue.visible);
        verify(issue.text.indexOf(data.issue) >= 0, issue.text);
        verify(issue.text.indexOf("512") >= 0);
        compare(page.draftPermissions[0].binary, "");
        const other = data.type === "keyboard" ? "plugin" : "keyboard";
        findChild(page, "permissionTypeSelect0").activated(page.permissionTypes.indexOf(other));
        wait(0);
        compare(findChild(page, "permissionBinaryField0").text, "");
        compare(page.draftPermissions[0].binary, "");
        compare(page.draftValid, false);
        compare(window.saveSpy.count, 0);
    }

    function test_keyboardAndPluginRiskUsesTargets() {
        const window = setupPage("keyboard", "^example-keyboard$");
        const page = window.page;
        for (const type of ["keyboard", "plugin"]) {
            page.setPermissionField("permission.target", "type", type);
            for (const mode of ["allow", "deny"]) {
                page.setPermissionField("permission.target", "mode", mode);
                wait(0);
                const risk = findChild(page, "permissionRiskExplanation");
                verify(risk.text.indexOf("matching targets") >= 0, risk.text);
                compare(risk.text.indexOf("binary"), -1);
            }
        }
    }

    function test_duplicatePatternStillUsesExactCapabilityPair() {
        const window = setupPage("keyboard", "^example$");
        const page = window.page;
        page.draftPermissions = [
            { id: "permission.target", binary: "^example$", type: "keyboard", mode: "ask" },
            { id: "permission.other", binary: "^example$", type: "plugin", mode: "deny" }
        ];
        compare(page.draftValid, true);
        page.setPermissionField("permission.other", "type", "keyboard");
        compare(page.draftValid, false);
        compare(page.permissionIssue("permission.target"), "Every target pattern and capability pair must be unique.");
        compare(page.saveEnabled, false);
        compare(window.saveSpy.count, 0);
    }
}
