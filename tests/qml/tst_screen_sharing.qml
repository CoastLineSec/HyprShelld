import QtQuick
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "ScreenSharing"
    width: 820
    height: 700
    visible: true
    when: windowShown

    Component {
        id: page
        Settings.ScreenSharingPage {
            width: testCase.width
            height: testCase.height
            portal: QtObject {
                property bool active: true
                property bool checking: false
                property bool busy: false
                property bool connected: true
                property bool sharingAvailable: true
                property bool captureAvailable: true
                property bool fileChooserAvailable: true
                property bool hyprlandRunning: false
                property string status: ""
                property string capturePath: ""
                property var requests: []
                function refresh() { requests.push("refresh"); checking = true; }
                function testSharing() { requests.push("share"); busy = true; }
                function testCapture() { requests.push("capture"); busy = true; }
                function cancel() { requests.push("cancel"); busy = false; }
            }
        }
    }

    function test_openAndRefreshOnlyReportAvailability() {
        const view = createTemporaryObject(page, this);
        const provider = view.portal;
        const refresh = findChild(view, "refreshScreenPortal");
        const share = findChild(view, "testScreenSharing");
        const capture = findChild(view, "testScreenCapture");
        compare(provider.requests.length, 0);
        verify(!findChild(view, "screenPortalResult").visible);
        verify(!findChild(view, "screenCapturePath").visible);
        compare(findChild(view, "hyprlandPortalValue").text, "Not detected");
        verify(share.enabled && capture.enabled);
        refresh.click();
        compare(provider.requests.join(","), "refresh");
        verify(!share.enabled && !capture.enabled && !refresh.enabled);
        compare(findChild(view, "desktopPortalValue").text, "Checking…");
        provider.checking = false;
        provider.hyprlandRunning = true;
        provider.captureAvailable = false;
        provider.fileChooserAvailable = false;
        compare(findChild(view, "hyprlandPortalValue").text, "Detected");
        compare(findChild(view, "fileChooserPortalValue").text, "Unavailable");
        verify(share.enabled && !capture.enabled);
        provider.sharingAvailable = false;
        provider.captureAvailable = true;
        verify(!share.enabled && capture.enabled);
        provider.connected = false;
        compare(findChild(view, "desktopPortalValue").text, "Disconnected");
        verify(!share.enabled && !capture.enabled && refresh.enabled);
        compare(provider.requests.join(","), "refresh");
    }

    function test_explicitTestsAndCancellation() {
        const view = createTemporaryObject(page, this);
        const provider = view.portal;
        const share = findChild(view, "testScreenSharing");
        const capture = findChild(view, "testScreenCapture");
        const cancel = findChild(view, "cancelScreenTest");
        verify(share.Accessible.description.includes("without recording"));
        verify(capture.Accessible.description.includes("entire display"));
        verify(!cancel.visible);
        share.click();
        compare(provider.requests.join(","), "share");
        verify(cancel.visible && !share.enabled && !capture.enabled);
        verify(!findChild(view, "refreshScreenPortal").enabled);
        cancel.click();
        verify(!cancel.visible && share.enabled && capture.enabled);
        capture.click();
        compare(provider.requests.join(","), "share,cancel,capture");
        verify(cancel.visible && !share.enabled && !capture.enabled);
        cancel.click();
        compare(provider.requests.join(","), "share,cancel,capture,cancel");
    }

    function test_resultAndPathArePlainTextAndHiddenWhenInactive() {
        const view = createTemporaryObject(page, this);
        const result = findChild(view, "screenPortalResult");
        const path = findChild(view, "screenCapturePath");
        view.portal.status = "Saved <b>file</b>";
        view.portal.capturePath = "/tmp/<img src='x'>.png";
        verify(result.visible && path.visible);
        compare(result.textFormat, Text.PlainText);
        compare(path.textFormat, TextEdit.PlainText);
        compare(path.text, view.portal.capturePath);
        verify(path.readOnly && path.selectByMouse);
        view.portal.active = false;
        verify(!findChild(view, "refreshScreenPortal").enabled);
        verify(!findChild(view, "testScreenSharing").enabled);
        verify(!findChild(view, "testScreenCapture").enabled);
        compare(result.text, "");
        compare(path.text, "");
        verify(!result.visible && !path.visible);
    }

    function test_narrowLayoutWrapsInstructionsAndFilePath() {
        const view = createTemporaryObject(page, this, {width: 310, height: 440});
        view.portal.status = "Screenshot saved";
        view.portal.capturePath = "/tmp/" + "screenshot-".repeat(20) + ".png";
        const hint = findChild(view, "screenCaptureHint");
        const button = findChild(view, "testScreenCapture");
        const path = findChild(view, "screenCapturePath");
        tryVerify(() => path.lineCount > 1 && hint.lineCount > 1 && button.y >= hint.y + hint.height);
        for (const name of ["refreshScreenPortal", "testScreenSharing", "testScreenCapture",
                            "screenCaptureHint", "screenCapturePath", "fileChooserPortalValue"]) {
            const item = findChild(view, name);
            verify(item.width > 0 && item.mapToItem(view, 0, 0).x >= 0, name);
            verify(item.mapToItem(view, item.width, 0).x <= view.width, name);
        }
        verify(view.contentHeight > view.height);
        compare(view.portal.requests.length, 0);
    }
}
