import QtQuick
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "HyprtoolkitDialogs"
    when: windowShown
    readonly property string preview: "background = rgb(141414)\ntext = rgb(ececec)\naccent = rgb(91a4ff)\nrounding_large = 12\n"

    Component {
        id: harness
        Window {
            width: 480
            height: 820
            visible: true
            property alias card: card
            property alias client: client

            QtObject {
                id: client
                property var status: ({ enabled: false, token: "token", preview: testCase.preview })
                property bool busy: false
                property string errorText: ""
                property int reads: 0
                property var requests: []
                function setEnabled(enabled) { requests = requests.concat([enabled]); }
                function refresh() { ++reads; }
            }

            Settings.HyprtoolkitCard {
                id: card
                width: parent.width
                client: client
            }
        }
    }

    function openCard() {
        const host = createTemporaryObject(harness, testCase);
        verify(host !== null);
        waitForRendering(host.card);
        return host;
    }

    function test_optInAndRestoreRequireConfirmationFromService() {
        const host = openCard();
        const toggle = findChild(host.card, "matchHyprlandDialogs");
        verify(toggle.enabled && !toggle.checked);
        compare(host.client.requests, []);
        mouseClick(toggle);
        compare(host.client.requests, [true]);
        verify(!toggle.checked);
        host.client.status = { token: "next", enabled: true, preview: preview, current: true };
        verify(toggle.checked);
        host.client.busy = true;
        verify(!toggle.enabled);
        host.client.busy = false;
        mouseClick(toggle);
        compare(host.client.requests, [true, false]);
        verify(toggle.checked);
    }

    function test_previewAndCompactLayout() {
        const host = openCard();
        host.width = 270;
        waitForRendering(host.card);
        mouseClick(findChild(host.card, "hyprtoolkitDetails"));
        const details = findChild(host.card, "hyprtoolkitPreview");
        tryVerify(() => details.visible);
        verify(details.text.includes("rounding_large = 12"));
        tryVerify(() => details.width > 0 && details.width <= host.width);
        compare(host.client.requests, []);
        mouseClick(findChild(host.card, "hyprtoolkitRefresh"));
        compare(host.client.reads, 1);
    }

    function test_conflictAndUnavailablePalette() {
        const host = openCard();
        const toggle = findChild(host.card, "matchHyprlandDialogs");
        host.client.status = { token: "", error: "Edited configuration" };
        verify(!toggle.enabled);
        compare(findChild(host.card, "hyprtoolkitStatus").text, "Edited configuration");
        host.client.status = { token: "new", enabled: false, preview: "" };
        verify(!toggle.enabled);
        host.client.status = { token: "existing", enabled: true, preview: "" };
        verify(toggle.enabled && toggle.checked);
        host.client.status = { token: "existing", enabled: true, preview: preview, current: false };
        const retry = findChild(host.card, "hyprtoolkitRetry");
        tryVerify(() => retry.visible && retry.enabled);
        waitForRendering(retry);
        mouseClick(retry);
        compare(host.client.requests, [true]);
    }
}
