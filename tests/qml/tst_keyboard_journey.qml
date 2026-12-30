import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import HyprShelld.UI
import HyprShelld.Client
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "KeyboardJourney"
    when: windowShown

    QtObject {
        id: preferences
        property string controlStyle: "simple"
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
        property bool available: true
        property bool effectiveAppearanceSupported: false
        property bool controlStyleSupported: true
    }

    Component {
        id: hostComponent

        ApplicationWindow {
            id: host
            width: 640
            height: 480
            visible: true
            palette: ShellPalette {}
            property alias page: page
            property alias profiles: profiles
            property bool showingProfiles: false
            property int refreshes: 0
            property int saves: 0
            property int globalRequests: 0

            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }

            Settings.InputPage {
                id: page
                anchors.fill: parent
                visible: !host.showingProfiles
                serviceAvailable: true
                keyboardJourney: profiles.keyboardJourney
                onKeyboardChoiceRequested: choice => {
                    if (profiles.openKeyboardChoice(choice))
                        host.showingProfiles = true;
                }
                onKeyboardLayoutsRequested: host.globalRequests++
                onManageInputDeviceProfilesRequested: host.showingProfiles = true
                onRefreshConnectedInputDevicesRequested: host.refreshes++
            }

            Settings.InputDevicesPage {
                id: profiles
                anchors.fill: parent
                visible: host.showingProfiles
                serviceAvailable: true
                writable: true
                sharedApplySafe: true
                catalogAvailable: true
                inputDevicesAvailable: true
                inputDevicesProjectionAvailable: true
                loadState: "normal"
                managementState: "managed"
                applyState: "current"
                revisionToken: "7"
                inputDeviceDiscoveryAvailable: true
                inputDeviceProjectionAvailable: true
                inputDeviceInventoryDigest: "a".repeat(64)
                inputDeviceProjectionInventoryDigest: inputDeviceInventoryDigest
                inputDeviceProjectionRevisionToken: "7"
                inputDevicesObservedAtMs: Date.now()
                allValues: ({
                    "hyprland.input.kb_layout": "us,de",
                    "hyprland.input.kb_variant": "dvorak,",
                    "hyprland.input.kb_options": "grp:ctrl_shift_toggle",
                    "hyprland.input.kb_model": "",
                    "hyprland.input.kb_rules": "",
                    "hyprland.input.kb_file": ""
                })
                inputDevices: [
                    {id: "travel", kind: "keyboard", selector: "travel", enabled: true,
                        overrides: {kb_layout: "de", kb_variant: "", kb_options: ""}}
                ]
                savedInputDevices: [
                    {id: "travel", selector: "travel", configuredKind: "keyboard", matchState: "not-observed"}
                ]
                connectedInputDevices: [
                    {sessionSelector: "desk", observedKind: "keyboard", savedSettingsState: "not-saved", activeKeymap: "German"},
                    {sessionSelector: "mouse", observedKind: "pointer", savedSettingsState: "not-saved"}
                ]
                onSaveRequested: host.saves++
            }
        }
    }

    function createHost() {
        const host = createTemporaryObject(hostComponent, testCase);
        verify(host);
        tryVerify(() => host.profiles.keyboardInventoryReady);
        tryCompare(host.page, "keyboardIndex", 0);
        host.page.revealKeyboard();
        tryVerify(() => findChild(host.page, "inputKeyboardLayouts").activeFocus);
        return host;
    }

    function test_keyboardRefreshWaitsForActivationAndRechecksVisibility() {
        const host = createHost();
        host.showingProfiles = true;
        wait(0);
        const before = host.refreshes;
        host.page.refreshConnectedInputDevicesRequested.connect(() => {
            host.profiles.inputDeviceDiscoveryBusy = true;
        });
        host.showingProfiles = false;
        host.showingProfiles = true;
        wait(0);
        compare(host.refreshes, before);
        host.showingProfiles = false;
        tryCompare(host, "refreshes", before + 1);
        verify(host.profiles.inputDeviceDiscoveryBusy);
        host.profiles.inputDeviceDiscoveryBusy = false;
        wait(0);
        compare(host.refreshes, before + 1);
    }

    function test_globalAndDeviceLayouts() {
        const host = createHost();
        const page = host.page;
        const chooser = findChild(page, "keyboardDeviceChooser");
        const summary = findChild(page, "keyboardDeviceSummary");
        compare(chooser.count, 2);
        verify(findChild(page, "keyboardGlobalSummary").text.includes("US (dvorak) · DE"));
        verify(chooser.displayText.includes("Connected · desk"));
        verify(summary.text.includes("Uses global layouts"));
        verify(summary.text.includes("German"));
        keyClick(Qt.Key_Space);
        compare(host.globalRequests, 1);
        keyClick(Qt.Key_Tab);
        tryVerify(() => findChild(page, "refreshKeyboardJourney").activeFocus);
        keyClick(Qt.Key_Tab);
        tryVerify(() => chooser.activeFocus);
        keyClick(Qt.Key_Down);
        tryCompare(page, "keyboardIndex", 1);
        verify(chooser.displayText.includes("Offline · travel"));
        verify(summary.text.includes("Device layouts · DE"));
        verify(summary.text.includes("Device shortcut · None"));
        keyClick(Qt.Key_Tab);
        tryVerify(() => findChild(page, "editSelectedKeyboard").activeFocus);
        keyClick(Qt.Key_Space);
        tryCompare(host, "showingProfiles", true);
        compare(host.profiles.editingDeviceId, "travel");
        const dialog = findChild(host.profiles, "deviceKeyboardLayoutsDialog");
        tryCompare(dialog, "opened", true);
        verify(!dialog.inheritOptions && !dialog.inheritLayouts);
        dialog.inheritOptions = true;
        dialog.inheritLayouts = true;
        dialog.save();
        tryCompare(dialog, "visible", false);
        compare(JSON.stringify(host.profiles.editingDevice.overrides), "{}");
        compare(host.saves, 0);
        host.showingProfiles = false;
        verify(!findChild(page, "inputKeyboardLayouts").enabled);
        verify(summary.text.includes("Uses global layouts"));
        verify(findChild(page, "keyboardDraftNotice").visible);
        compare(findChild(page, "manageKeyboardProfiles").text, "Resume profile…");
    }

    function test_staleInventoryDoesNotRetargetAnEdit() {
        const host = createHost();
        const page = host.page;
        const first = page.selectedKeyboard;
        page.selectedKeyboardKey = first.key;
        host.profiles.inputDeviceInventoryDigest = "b".repeat(64);
        verify(!host.profiles.openKeyboardChoice(first));
        host.profiles.connectedInputDevices = [];
        compare(page.selectedKeyboard, null);
        compare(page.keyboardIndex, -1);
        verify(!findChild(page, "editSelectedKeyboard").visible);
        verify(!host.profiles.draftDirty);
        host.profiles.inputDeviceDiscoveryAvailable = false;
        verify(page.keyboardChoices[0].label.includes("status unknown"));
        verify(!page.keyboardChoices[0].label.includes("Offline"));
        host.profiles.inputDeviceDiscoveryBusy = true;
        verify(!host.profiles.openKeyboardChoice(page.keyboardChoices[0]));
        compare(host.saves, 0);
    }

    function test_profileNotCreatedDuringCompetingEdit() {
        const host = createHost();
        const page = host.page;
        const edit = findChild(page, "editSelectedKeyboard");
        verify(edit.enabled);
        page.externalChangeWhileEditing = true;
        verify(!edit.enabled);
        verify(!host.profiles.draftDirty);
        page.externalChangeWhileEditing = false;
        edit.click();
        tryCompare(host, "showingProfiles", true);
        const dialog = findChild(host.profiles, "deviceKeyboardLayoutsDialog");
        tryCompare(dialog, "opened", true);
        verify(dialog.inheritOptions && dialog.inheritLayouts);
        compare(host.profiles.editingDevice.selector, "desk");
        compare(host.profiles.draftInputDevices.length, 2);
        dialog.reject();
        host.showingProfiles = false;
        verify(!host.profiles.openKeyboardChoice(page.selectedKeyboard));
        verify(!edit.visible);
        host.profiles.closeEditor();
        verify(host.profiles.openKeyboardChoice(page.selectedKeyboard));
        compare(host.profiles.draftInputDevices.length, 2);
        compare(host.saves, 0);
    }

    function test_fitsAllStylesAndRetainsSelection() {
        const host = createHost();
        const page = host.page;
        const chooser = findChild(page, "keyboardDeviceChooser");
        const layouts = findChild(page, "inputKeyboardLayouts");
        const scroll = findChild(page, "inputOptionsScrollView");
        page.selectedKeyboardKey = page.keyboardChoices[1].key;
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            preferences.controlStyle = style;
            for (const size of [[412, 480], [640, 480], [1080, 720], [1440, 900]]) {
                host.width = size[0];
                host.height = size[1];
                verify(waitForPolish(host));
                tryVerify(() => layouts.mapToItem(scroll, 0, 0).y >= 0);
                verify(layouts.activeFocus);
                compare(page.selectedKeyboard.id, "travel");
                for (const control of [chooser, findChild(page, "manageKeyboardProfiles"),
                        findChild(page, "editSelectedKeyboard"), findChild(page, "keyboardGlobalSummary")]) {
                    const left = control.mapToItem(page, 0, 0).x;
                    verify(left >= 0 && left + control.width <= page.width + 1,
                        style + " " + size + " " + control.objectName);
                }
            }
        }
    }
}
