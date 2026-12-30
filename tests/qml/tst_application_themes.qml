import QtQuick
import QtTest
import HyprShelld.Client
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "ApplicationThemes"
    when: windowShown

    Component {
        id: appearance
        Window {
            width: 520
            height: 680
            visible: true
            Settings.AppearancePage {
                anchors.fill: parent
                identityConfiguration: ConfigClient
            }
        }
    }

    function test_appearanceIncludesApplicationThemes() {
        const host = createTemporaryObject(appearance, testCase);
        verify(host !== null);
        const control = findChild(host, "applicationThemesSwitch");
        verify(!!control, "Appearance needs an application themes control");
        verify(control.visible && !control.enabled);
        compare(control.Accessible.name, "Sync application themes");
    }

    Component {
        id: harness
        Window {
            width: 720
            height: 840
            visible: true
            property alias config: config
            property alias client: client
            property alias card: card

            QtObject {
                id: config
                property string controlStyle: "simple"
                property bool available: true
                property bool busy: false
                property bool applicationThemesSupported: true
                property bool applicationThemesEnabled: false
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: "system"
                property bool effectiveAppearanceSupported: true
                property string effectiveAppearanceMode: "dark"
                property string lastErrorOperation: ""
                property string lastErrorMessage: ""
                property var requests: []
                function setApplicationThemesEnabled(value) { requests = requests.concat([value]); }
            }
            QtObject {
                id: client
                property var status: ({ status: "disabled", desktop: "none", enabled: false })
                property bool busy: false
                property string errorText: ""
                property var actions: []
                function restore() { actions = actions.concat(["restore"]); }
                function retry() { actions = actions.concat(["retry"]); }
                function refresh() { actions = actions.concat(["refresh"]); }
            }

            Binding { target: ShellTheme; property: "appearanceProvider"; value: config }
            Settings.ApplicationThemesCard {
                id: card
                width: parent.width
                configuration: config
                client: client
            }
        }
    }

    function openCard() {
        const host = createTemporaryObject(harness, testCase);
        verify(host !== null);
        verify(waitForRendering(host.card));
        return host;
    }

    function test_savedSwitchAndUnavailableService() {
        const host = openCard();
        const toggle = findChild(host.card, "applicationThemesSwitch");
        const action = findChild(host.card, "applicationThemesRecovery");
        verify(toggle.enabled && !toggle.checked && !action.visible);
        host.client.status = {};
        verify(toggle.enabled);
        compare(host.card.syncState, "unavailable");
        verify(host.card.detail.includes("unavailable"));
        host.requestActivate();
        tryCompare(host, "active", true);
        toggle.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Space);
        compare(host.config.requests, [true]);
        verify(!toggle.checked);
        host.config.busy = true;
        verify(!toggle.enabled && !action.enabled);
        host.config.busy = false;
        host.config.lastErrorMessage = "The saved settings changed.";
        host.config.lastErrorOperation = "application-themes";
        compare(findChild(host.card, "applicationThemesError").text, host.config.lastErrorMessage);
        host.config.lastErrorOperation = "colors";
        verify(!findChild(host.card, "applicationThemesError").visible);
        host.config.applicationThemesEnabled = true;
        verify(toggle.checked);
        waitForRendering(action);
        mouseClick(action);
        compare(host.client.actions, ["refresh"]);
        mouseClick(toggle);
        compare(host.config.requests, [true, false]);
        verify(toggle.checked);
        host.config.applicationThemesSupported = false;
        verify(!toggle.enabled && !toggle.checked);
        host.config.available = false;
        verify(!toggle.enabled);
    }

    function test_independentReadings() {
        const host = openCard();
        const requested = findChild(host.card, "applicationThemesRequested");
        const effective = findChild(host.card, "applicationThemesEffective");
        const desktop = findChild(host.card, "applicationThemesDesktop");
        compare(requested.value, "Dark");
        compare(effective.value, "Dark");
        compare(desktop.value, "No preference");
        host.config.applicationThemesEnabled = true;
        compare(host.card.syncState, "waiting");
        host.client.status = { status: "synced", desktop: "dark", enabled: true };
        compare(host.card.syncState, "synced");
        host.config.appearanceMode = "automatic";
        host.config.appearanceAutomationSource = "night-light";
        host.config.effectiveAppearanceMode = "light";
        compare(requested.value, "Automatic · Night Light");
        compare(effective.value, "Light");
        compare(desktop.value, "Dark");
        compare(host.card.syncState, "waiting");
        host.client.status = { status: "verifying", desktop: "unknown", enabled: true };
        compare(host.card.syncState, "verifying");
        compare(desktop.value, "Unknown");
        host.config.appearanceAutomationSource = "schedule";
        compare(requested.value, "Automatic · Custom schedule");
        host.config.appearanceAutomationSource = "desktop";
        host.client.status = { status: "following", desktop: "light", enabled: true, canRetry: true };
        compare(requested.value, "Automatic · Desktop");
        compare(desktop.value, "Light");
        verify(!findChild(host.card, "applicationThemesRecovery").visible);
        compare(host.card.syncState, "following");
        host.config.effectiveAppearanceSupported = false;
        compare(effective.value, "Unknown");
        host.config.available = false;
        compare(requested.value, "Unknown");
        compare(host.card.syncState, "unavailable");
        compare(host.client.actions, []);
        compare(host.config.requests, []);
    }

    function test_explicitRecoveryOnly() {
        const host = openCard();
        const action = findChild(host.card, "applicationThemesRecovery");
        host.client.status = { enabled: true, status: "overridden", desktop: "light",
            message: "An external change paused sync.", canRetry: true };
        verify(!action.visible);
        host.config.applicationThemesEnabled = true;
        compare(host.card.detail, host.client.status.message);
        tryVerify(() => action.visible && action.enabled);
        compare(action.text, "Use shell mode");
        host.client.busy = true;
        verify(!action.enabled);
        host.client.busy = false;
        waitForRendering(action);
        mouseClick(action);
        compare(host.client.actions, ["retry"]);
        host.config.applicationThemesEnabled = false;
        verify(!action.visible);
        host.client.status = { enabled: false, status: "disabled", desktop: "dark", canRestore: true };
        compare(action.text, "Restore preference");
        waitForRendering(action);
        mouseClick(action);
        compare(host.client.actions, ["retry", "restore"]);
        host.client.status = { enabled: false, status: "disabled", desktop: "light", canRestore: false };
        verify(!action.visible);
        compare(host.config.requests, []);
    }

    function test_narrow_data() {
        return ["simple", "fluid", "structured", "precise"].map(style => ({tag: style, style: style}));
    }

    function test_narrow(data) {
        const host = openCard();
        host.width = 270;
        host.config.controlStyle = data.style;
        host.config.appearanceMode = "automatic";
        host.config.appearanceAutomationSource = "schedule";
        host.client.status = { enabled: false, status: "disabled", desktop: "none", canRestore: true,
            message: "You can restore the previous desktop preference." };
        waitForRendering(host.card);
        compare(ShellTheme.controlStyle, data.style);
        for (const name of ["Switch", "Requested", "Effective", "Desktop", "Status", "Detail", "Recovery"]) {
            const item = findChild(host.card, "applicationThemes" + name);
            const p = item.mapToItem(host.card, 0, 0);
            verify(item.visible && item.width > 0 && item.height > 0, name);
            verify(p.x >= 0 && p.x + item.width <= host.card.width + 1, name);
            verify(p.y >= 0 && p.y + item.height <= host.card.height + 1, name);
            if (name === "Switch" || name === "Recovery")
                verify(item.height >= 44 && item.width >= 44, name);
        }
    }
}
