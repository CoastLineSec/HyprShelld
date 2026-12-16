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
                property var status: ({ enabled: false, personal: true, token: "token", preview: testCase.preview })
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

    function test_automaticHasNoSeparateSetting() {
        const host = openCard();
        verify(!findChild(host.card, "matchHyprlandDialogs"));
        host.client.status = { token: "auto", enabled: true, current: true, preview: preview };
        verify(!host.card.visible);
        host.client.status = { enabled: true, current: false, preview: "" };
        verify(!host.card.visible);
        host.client.status = {};
        verify(!host.card.visible);
        compare(host.client.requests, []);
    }

    function test_reviewIsBoundToFileAndPalette() {
        const host = openCard();
        const review = findChild(host.card, "hyprtoolkitDetails");
        const adopt = findChild(host.card, "hyprtoolkitAdopt");
        const restore = findChild(host.card, "hyprtoolkitRestore");
        verify(review.enabled && !adopt.visible && !restore.visible);
        mouseClick(review);
        tryVerify(() => adopt.visible);
        host.client.status = { token: "updated", personal: true, enabled: false, preview: preview };
        verify(!adopt.visible);
        compare(host.client.requests, []);
        mouseClick(review);
        waitForRendering(adopt);
        mouseClick(adopt);
        compare(host.client.requests, [true]);
        verify(!restore.visible);
        host.client.status = { token: "next", personal: true, enabled: true, preview: preview, current: true };
        verify(!adopt.visible && restore.visible);
        host.client.busy = true;
        verify(!restore.enabled);
        host.client.busy = false;
        waitForRendering(restore);
        mouseClick(restore);
        compare(host.client.requests, [true, false]);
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
        const review = findChild(host.card, "hyprtoolkitDetails");
        host.client.status = { token: "", error: "Edited configuration" };
        verify(!review.visible);
        compare(findChild(host.card, "hyprtoolkitStatus").text, "Edited configuration");
        host.client.status = { token: "new", personal: true, enabled: false, preview: "" };
        verify(!review.enabled);
        host.client.status = { token: "existing", personal: true, enabled: true, preview: "" };
        verify(findChild(host.card, "hyprtoolkitRestore").enabled);
        host.client.status = { token: "existing", enabled: true, preview: preview, current: false };
        const retry = findChild(host.card, "hyprtoolkitRetry");
        tryVerify(() => retry.visible && retry.enabled);
        waitForRendering(retry);
        mouseClick(retry);
        compare(host.client.requests, [true]);
    }
}
