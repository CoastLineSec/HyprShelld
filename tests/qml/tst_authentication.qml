import QtQuick
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "Authentication"
    width: 820
    height: 700
    visible: true
    when: windowShown

    Component {
        id: page
        Settings.AuthenticationPage {
            width: testCase.width
            height: testCase.height
            readiness: QtObject {
                property bool active: true
                property bool checking: false
                property string authority: "available"
                property string agent: "hyprland"
                property string helper: "socket"
                property int requests: 0
                function refresh() { requests += 1; checking = true; }
            }
        }
    }

    function test_refreshAndPause() {
        const view = createTemporaryObject(page, this);
        const provider = view.readiness;
        const refresh = findChild(view, "refreshAuthentication");
        compare(provider.requests, 0);
        compare(findChild(view, "polkitAuthorityValue").text, "Responding");
        compare(findChild(view, "authenticationAgentValue").text, "hyprpolkitagent detected");
        compare(findChild(view, "authenticationHelperValue").text, "Socket detected");
        refresh.click();
        compare(provider.requests, 1);
        verify(!refresh.enabled);
        compare(findChild(view, "authenticationAgentValue").text, "Checking…");
        provider.checking = false;
        provider.authority = "inactive";
        provider.helper = "missing";
        compare(findChild(view, "polkitAuthorityValue").text, "Inactive");
        compare(findChild(view, "authenticationHelperValue").text, "Not detected");
        verify(findChild(view, "authenticationHelperHint").text.includes("polkit-agent-helper.socket"));
        provider.active = false;
        verify(!refresh.enabled);
        compare(findChild(view, "authenticationAgentValue").text, "Paused");
        compare(findChild(view, "authenticationAgentHint").text, "");
    }

    function test_agentMessages_data() {
        return [
            {tag: "other", label: "Another agent detected"},
            {tag: "multiple", label: "Multiple agents detected"},
            {tag: "configured", label: "Another agent configured"},
            {tag: "missing", label: "Service missing"},
            {tag: "masked", label: "Service masked"},
            {tag: "inactive", label: "No agent detected"},
            {tag: "failed", label: "Service failed"},
            {tag: "unknown", label: "Unverified"}
        ];
    }

    function test_agentMessages(data) {
        const view = createTemporaryObject(page, this);
        view.readiness.agent = data.tag;
        view.readiness.authority = "unknown";
        view.readiness.helper = "unknown";
        compare(findChild(view, "authenticationAgentValue").text, data.label);
        verify(findChild(view, "authenticationAgentHint").text.length > 0);
        compare(findChild(view, "authenticationHelperValue").text, "Unverified");
        compare(findChild(view, "polkitAuthorityValue").text, "Unverified");
        compare(view.readiness.requests, 0);
    }

    function test_narrowLayout() {
        const view = createTemporaryObject(page, this, {width: 310, height: 440});
        view.readiness.agent = "failed";
        view.readiness.helper = "missing";
        tryVerify(() => view.contentHeight > view.height);
        for (const name of ["refreshAuthentication", "polkitAuthorityValue", "authenticationAgentHint",
                            "authenticationAgentValue", "authenticationHelperValue", "authenticationHelperHint"]) {
            const item = findChild(view, name);
            verify(item.width > 0 && item.mapToItem(view, 0, 0).x >= 0, name);
            verify(item.mapToItem(view, item.width, 0).x <= view.width, name);
        }
        verify(findChild(view, "authenticationHelperHint").lineCount > 1);
    }
}
