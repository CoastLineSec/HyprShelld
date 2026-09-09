import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "ColorPicker"
    when: windowShown

    Component {
        id: fixture
        ApplicationWindow {
            width: 760
            height: 900
            visible: true
            property alias picker: picker
            property color callerColor: "#123456"
            ColorPicker {
                id: picker
                parent: Overlay.overlay
                recentColors: ["#112233", "#445566", "#778899", "#ffffff", "#000000", "#ff0000"]
                onColorAccepted: color => callerColor = color
            }
        }
    }
    SignalSpy { id: acceptedSpy; signalName: "colorAccepted" }
    SignalSpy { id: copySpy; signalName: "copyRequested" }
    SignalSpy { id: screenSpy; signalName: "screenPickRequested" }

    function openFixture(properties) {
        const window = createTemporaryObject(fixture, testCase, properties || {});
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        acceptedSpy.target = window.picker;
        copySpy.target = window.picker;
        screenSpy.target = window.picker;
        acceptedSpy.clear();
        copySpy.clear();
        screenSpy.clear();
        window.picker.begin(window.callerColor);
        tryCompare(window.picker, "opened", true);
        tryCompare(findChild(window.picker, "colorPickerSvPlane"), "activeFocus", true);
        verify(waitForPolish(window));
        return window;
    }

    function reveal(picker, item) {
        const scroll = findChild(picker, "colorPickerScroll");
        const flickable = scroll.contentItem;
        item.forceActiveFocus();
        tryCompare(item, "activeFocus", true);
        verify(waitForPolish(item.Window.window));
        const point = item.mapToItem(flickable.contentItem, 0, 0);
        flickable.contentY = Math.max(0, Math.min(point.y - 10,
            flickable.contentHeight - flickable.height));
        waitForRendering(item);
        tryVerify(() => {
            const visiblePoint = item.mapToItem(scroll, 0, 0);
            return visiblePoint.y >= 0 && visiblePoint.y + item.height <= scroll.height;
        });
    }

    function test_cancelPreservesCallerClipboardAndRecents_data() {
        return [{tag: "button", way: "button"}, {tag: "escape", way: "escape"},
            {tag: "close", way: "close"}, {tag: "outside", way: "outside"}];
    }

    function test_cancelPreservesCallerClipboardAndRecents(data) {
        const window = openFixture();
        const picker = window.picker;
        const original = window.callerColor;
        const recents = JSON.stringify(picker.recentColors);
        picker.model.text = "#ABCDEF80";
        verify(picker.colorValid);
        verify(picker.draftColor !== original);
        if (data.way === "button")
            mouseClick(findChild(picker, "colorPickerCancel"));
        else if (data.way === "escape")
            keyClick(Qt.Key_Escape);
        else if (data.way === "outside")
            mouseClick(window.contentItem, 2, 2);
        else
            picker.close();
        tryCompare(picker, "visible", false);
        compare(window.callerColor, original);
        compare(picker.draftColor, original);
        compare(acceptedSpy.count, 0);
        compare(copySpy.count, 0);
        compare(JSON.stringify(picker.recentColors), recents);
    }

    function test_acceptIsExplicitAndExact() {
        const window = openFixture();
        const picker = window.picker;
        picker.model.text = "#ABCDEF80";
        const draft = picker.draftColor;
        compare(window.callerColor, Qt.color("#123456"));
        compare(acceptedSpy.count, 0);
        mouseClick(findChild(picker, "colorPickerAccept"));
        compare(acceptedSpy.count, 1);
        compare(acceptedSpy.signalArguments[0][0], draft);
        compare(window.callerColor, draft);
        compare(copySpy.count, 0);
        tryCompare(picker, "visible", false);
    }

    function test_invalidInputBlocksAcceptAndCopy() {
        const window = openFixture();
        const picker = window.picker;
        const field = findChild(picker, "colorPickerValue");
        picker.model.text = "#invalid";
        compare(picker.colorValid, false);
        compare(findChild(picker, "colorPickerAccept").enabled, false);
        compare(findChild(picker, "colorPickerCopy").enabled, false);
        compare(findChild(picker, "colorPickerValidation").visible, true);
        reveal(picker, field);
        field.forceActiveFocus();
        keyClick(Qt.Key_Return);
        compare(picker.visible, true);
        compare(acceptedSpy.count, 0);
        compare(copySpy.count, 0);
        picker.model.text = "#112233";
        compare(picker.colorValid, true);
        keyClick(Qt.Key_Return);
        compare(acceptedSpy.count, 1);
    }

    function test_copyDoesNotAcceptOrClose() {
        const window = openFixture();
        const picker = window.picker;
        picker.model.text = "#ABCDEF80";
        const button = findChild(picker, "colorPickerCopy");
        reveal(picker, button);
        mouseClick(button);
        compare(copySpy.count, 1);
        compare(copySpy.signalArguments[0][0], "#ABCDEF80");
        compare(copySpy.signalArguments[0][1], picker.draftColor);
        compare(acceptedSpy.count, 0);
        compare(window.callerColor, Qt.color("#123456"));
        compare(picker.visible, true);
        picker.reject();
        compare(acceptedSpy.count, 0);
    }

    function test_screenSampleAndCancellationStayLocal() {
        const window = openFixture();
        const picker = window.picker;
        picker.model.text = "#ABCDEF80";
        const draft = picker.draftColor;
        const button = findChild(picker, "colorPickerScreen");
        reveal(picker, button);
        mouseClick(button);
        tryCompare(screenSpy, "count", 1);
        tryCompare(picker, "visible", false);
        compare(picker.draftColor, draft);
        picker.resume();
        tryCompare(picker, "opened", true);
        compare(picker.draftColor, draft);
        reveal(picker, button);
        mouseClick(button);
        tryCompare(screenSpy, "count", 2);
        tryCompare(picker, "visible", false);
        picker.applySample("#A1B2C3");
        tryCompare(picker, "opened", true);
        compare(picker.draftColor, Qt.color("#A1B2C3"));
        compare(window.callerColor, Qt.color("#123456"));
        compare(acceptedSpy.count, 0);
        compare(copySpy.count, 0);
        picker.reject();
        tryCompare(picker, "visible", false);
        compare(picker.draftColor, Qt.color("#123456"));
    }

    function test_screenFailureKeepsRepairableDraft() {
        const window = openFixture();
        const picker = window.picker;
        picker.model.text = "#345678";
        const button = findChild(picker, "colorPickerScreen");
        reveal(picker, button);
        mouseClick(button);
        tryCompare(picker, "visible", false);
        picker.errorMessage = "Screen sampling is unavailable";
        picker.resume();
        tryCompare(picker, "opened", true);
        compare(picker.draftColor, Qt.color("#345678"));
        compare(picker.colorValid, true);
        compare(findChild(picker, "colorPickerValidation").visible, true);
        compare(findChild(picker, "colorPickerAccept").enabled, true);
        compare(copySpy.count, 0);
    }

    function test_compactErrorsAreRevealed() {
        const window = openFixture({width: 340, height: 480});
        const picker = window.picker;
        const scroll = findChild(picker, "colorPickerScroll");
        const validation = findChild(picker, "colorPickerValidation");
        const copy = findChild(picker, "colorPickerCopyCmyk");
        reveal(picker, copy);
        picker.errorMessage = "The recent color could not be saved. Please try again.";
        tryVerify(() => {
            const point = validation.mapToItem(scroll, 0, 0);
            return point.y >= 0 && point.y + validation.height <= scroll.height;
        });
        picker.sampling = true;
        picker.close();
        tryCompare(picker, "visible", false);
        picker.errorMessage = "Screen sampling is unavailable. Please try again.";
        picker.resume();
        tryCompare(picker, "opened", true);
        tryVerify(() => {
            const point = validation.mapToItem(scroll, 0, 0);
            return point.y >= 0 && point.y + validation.height <= scroll.height;
        });
        compare(acceptedSpy.count, 0);
        compare(copySpy.count, 0);
    }

    function test_swatchesAndRecentLimit() {
        const window = openFixture();
        const picker = window.picker;
        compare(picker.model.standardColors.length, 51);
        const standards = findChild(picker, "colorPickerSwatches");
        const recents = findChild(picker, "colorPickerRecents");
        const button = Array.from(standards.children).find(child => child.objectName === "colorPickerSwatch-50");
        verify(button !== undefined);
        compare(Array.from(standards.children).filter(child => child.objectName.startsWith("colorPickerSwatch-")).length, 51);
        compare(Array.from(recents.children).filter(child => child.objectName.startsWith("colorPickerRecent-")).length, 5);
        reveal(picker, button);
        mouseClick(button);
        compare(picker.draftColor, Qt.color("#212121"));
        compare(copySpy.count, 0);
        compare(acceptedSpy.count, 0);
        verify(button.width >= 44);
        verify(button.height >= 44);
    }

    function test_keyboardPlaneAndOpaqueControl() {
        const window = openFixture();
        const picker = window.picker;
        picker.close();
        picker.allowAlpha = false;
        picker.begin("#0088FF");
        tryCompare(picker, "opened", true);
        compare(findChild(picker, "colorPickerAlpha").visible, false);
        const plane = findChild(picker, "colorPickerSvPlane");
        reveal(picker, plane);
        plane.forceActiveFocus();
        tryCompare(plane, "activeFocus", true);
        const previous = picker.model.saturation;
        keyClick(Qt.Key_Left);
        verify(picker.model.saturation < previous);
        const brightness = picker.model.value;
        keyClick(Qt.Key_Down);
        verify(picker.model.value < brightness);
        compare(picker.model.alpha, 1);
        compare(plane.Accessible.name, "Saturation and brightness");
        compare(copySpy.count, 0);
        compare(acceptedSpy.count, 0);
    }

    function test_compactRtl_data() {
        return [{tag: "ltr", direction: Qt.LeftToRight}, {tag: "rtl", direction: Qt.RightToLeft}];
    }

    function test_framePreservesContentMargin() {
        const window = openFixture();
        const picker = window.picker;
        const originalWidth = picker.width;
        const originalContentWidth = picker.availableWidth;
        const originalViewportHeight = picker.contentItem.height;
        compare(picker.padding - picker.renderedFrameWidth, 17);
        picker.frameWidth = 5;
        tryCompare(picker, "width", originalWidth + 8);
        verify(waitForPolish(window));
        compare(picker.availableWidth, originalContentWidth);
        compare(picker.contentItem.height, originalViewportHeight);
        compare(picker.padding - picker.renderedFrameWidth, 17);
        compare(picker.outerCornerRadius, 23);
        picker.frameWidth = 0;
        tryCompare(picker, "width", originalWidth - 2);
        verify(waitForPolish(window));
        compare(picker.availableWidth, originalContentWidth);
        compare(picker.contentItem.height, originalViewportHeight);
        compare(picker.padding, 17);
    }

    function test_compactRtl(data) {
        const window = openFixture({width: 340, height: 480});
        const picker = window.picker;
        picker.layoutDirection = data.direction;
        waitForRendering(picker.contentItem);
        verify(picker.width <= window.width);
        verify(picker.height <= window.height);
        const scroll = findChild(picker, "colorPickerScroll");
        verify(scroll.contentItem.contentWidth <= scroll.width + 1);
        const accept = findChild(picker, "colorPickerAccept");
        const cancel = findChild(picker, "colorPickerCancel");
        verify(accept.height >= 44);
        verify(cancel.height >= 44);
        const copy = findChild(picker, "colorPickerCopyCmyk");
        reveal(picker, copy);
        const point = copy.mapToItem(scroll, 0, 0);
        verify(point.y >= -1);
        verify(point.y + copy.height <= scroll.height + 1);
        mouseClick(copy);
        compare(copySpy.count, 1);
        const format = findChild(picker, "colorPickerFormat");
        compare(format.Accessible.name, "Color format");
        picker.reject();
    }
}
