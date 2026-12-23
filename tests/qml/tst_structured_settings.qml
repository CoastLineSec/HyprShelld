import QtQuick
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "StructuredSettings"
    when: windowShown
    width: 720
    height: 640
    visible: true

    Component { id: devices; Settings.InputDevicesPage { width: 720; height: 640 } }
    Component { id: rules; Settings.RulesPage { width: 720; height: 640 } }
    Component { id: environment; Settings.EnvironmentVariablesPage { width: 720; height: 640 } }
    Component { id: shortcuts; Settings.BindingsPage { width: 720; height: 640 } }
    Component {
        id: editor
        Settings.BindingEditor {
            width: 600
            controlsEnabled: true
            supportsHyprland057: true
            onRecordModified: record => binding = record
        }
    }
    Component {
        id: gesture
        Settings.GestureEditor {
            width: 420
            controlsEnabled: true
            supportsHyprland057: true
            gesture: ({
                id: "swipe", fingers: 3, direction: "horizontal",
                scale: 1.5, action: {type: "workspace"},
                disableInhibit: false, modifiers: []
            })
            onRecordModified: record => gesture = record
        }
    }
    Component {
        id: workspace
        Settings.WorkspaceRuleEditor {
            width: 425
            height: 540
        }
    }

    function test_optionalDeviceFieldsAndCustomCurve() {
        const page = createTemporaryObject(devices, testCase);
        const overrides = {
            output: "DP-1", tags: "desk, edit", accel_profile: "custom 0.5 0 1",
            scroll_points: "0.5 0 1"
        };
        compare(page.overrideDefinitions.length, 39);
        verify(!page.validateOverrides(overrides));
        page.supportsHyprland057 = true;
        compare(page.overrideDefinitions.length, 42);
        verify(page.validateOverrides(overrides));
        verify(page.validateOverrides({output: "[[Auto]]", scroll_points: ""}));
        for (const invalid of ["custom", "custom 0 1 2", "custom 0.1 1", "custom 1 -1 2"])
            verify(!page.validateOverrides({accel_profile: invalid}));
        for (const invalid of ["0 1 2", "1 NaN 2", "1 0  2"])
            verify(!page.validateOverrides({scroll_points: invalid}));
        verify(!page.validateOverrides({tags: "desk,,edit"}));
        verify(!page.validateOverrides({output: "not a connector"}));
    }

    function test_windowEffectsAndEnvironmentOptIn() {
        const page = createTemporaryObject(rules, testCase);
        const effects = {no_glow: true, no_wobble: false, no_xdg_drags: true};
        verify(!page.validateFieldMap(effects, "window", "effects"));
        page.supportsHyprland057 = true;
        compare(page.windowEffectDefinitions.length, 59);
        verify(page.definitionsValid);
        verify(page.validateFieldMap(effects, "window", "effects"));
        verify(!page.validateFieldMap(effects, "layer", "effects"));
        verify(!page.validateFieldMap({no_glow: 1}, "window", "effects"));

        const env = createTemporaryObject(environment, testCase);
        const record = {id: "cursor", name: "XCURSOR_SIZE", value: "24", scope: "hyprland-dbus"};
        verify(!env.validateEnvironmentRecord(record));
        env.supportsHyprland057 = true;
        verify(env.validateEnvironmentRecord(record));
        compare(env.environmentExample(record), 'hl.env("XCURSOR_SIZE", "24", true)');
        record.scope = "hyprland";
        compare(env.environmentExample(record), 'hl.env("XCURSOR_SIZE", "24")');
    }

    function test_mouseHandlingAndSleepNotice() {
        const page = createTemporaryObject(shortcuts, testCase);
        const action = {actionType: "dispatcher", id: "dpms", runtimeAvailable: true};
        page.bindingActions = [action];
        const control = createTemporaryObject(editor, testCase, {
            actions: [action],
            binding: {
                id: "display", key: "mouse:276", submap: "", modifiers: [],
                enabled: true, description: "Toggle display", options: page.defaultOptions(),
                actionType: "dispatcher", action: "dpms", arguments: {}
            }
        });
        verify(findChild(control, "bindingSleepNotice").visible);
        const issue = () => page.bindingIssue(control.binding, new Set(), new Set(), new Set());
        control.setOption("locked", true);
        control.setOption("mouse", true);
        compare(control.binding.options.mouse, true);
        compare(control.binding.options.locked, false);
        verify(issue().length > 0);
        page.supportsHyprland057 = true;
        compare(issue(), "");
        for (const key of ["release", "repeating", "locked", "drag"]) {
            control.setOption(key, true);
            compare(control.binding.options.mouse, undefined);
            compare(issue(), "");
            control.setOption("mouse", true);
            compare(issue(), "");
        }
        control.setOption("mouse", false);
        compare(control.binding.options.mouse, undefined);
    }

    function test_swipeMagnitudeAndDirectionAreIndependent() {
        const control = createTemporaryObject(gesture, testCase);
        const reverse = findChild(control, "gestureReverseMovement");
        verify(reverse.visible);
        reverse.checked = true;
        reverse.toggled();
        compare(control.gesture.scale, -1.5);
        const scale = findChild(control, "gestureScale");
        compare(scale.value, 1.5);
        scale.valueModified(0.25);
        compare(control.gesture.scale, -0.25);
        control.setDirection("pinch");
        compare(control.gesture.scale, 1);
        verify(!reverse.visible);
    }

    function test_workspaceLayoutPreviewTracksTheDraft() {
        const rule = {
            id: "work", selector: "2", enabled: true, monitor: "",
            persistent: false, isDefault: false, layout: "master",
            overrides: {no_border: true, no_shadow: true}
        };
        const control = createTemporaryObject(workspace, testCase, {rule});
        const preview = findChild(control, "workspaceRuleLayoutPreview");
        verify(preview !== null);
        compare(preview.layoutMode, "master");
        compare(preview.borderSize, 0);
        verify(!preview.shadowEnabled);
        control.rule = Object.assign({}, rule, {layout: "scrolling", overrides: {border_size: 3}});
        compare(preview.layoutMode, "scrolling");
        compare(preview.borderSize, 3);
        control.rule = Object.assign({}, rule, {layout: ""});
        tryVerify(() => !findChild(control, "workspaceRuleLayoutPreview"));
    }
}
