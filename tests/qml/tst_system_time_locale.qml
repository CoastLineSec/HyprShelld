pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "SystemTimeLocaleCard"
    when: windowShown

    Component {
        id: fixture
        Window {
            id: window
            visible: true
            width: 720
            height: 660
            property bool mirrored: false
            readonly property alias card: card
            readonly property alias service: service
            QtObject {
                id: service
                property bool ready: true
                property bool busy: false
                property bool inherited: true
                property string currentLocale: "en_US.utf8"
                property string errorText: ""
                property var choices: [
                    {value: "en_US.UTF-8", region: "en", label: "English (United States) · en_US.UTF-8", example: "12/31/2026 5:30 PM"},
                    {value: "de_DE.UTF-8", region: "de", label: "Deutsch (Deutschland) · de_DE.UTF-8", example: "31.12.2026 17:30"},
                    {value: "en_GB.UTF-8", region: "en-GB", label: "English (United Kingdom) · en_GB.UTF-8", example: "31/12/2026 17:30"}
                ]
                property var calls: []
                signal applied()
                function isCurrent(value) { return value === currentLocale.replace(".utf8", ".UTF-8"); }
                function refresh() { calls.push("refresh"); busy = true; }
                function apply(value) { calls.push(value); busy = true; }
            }
            Settings.SystemTimeLocaleCard {
                id: card
                x: 12
                y: 12
                width: window.width - 24
                service: service
                personalLocale: ""
                LayoutMirroring.enabled: window.mirrored
                LayoutMirroring.childrenInherit: true
            }
        }
    }

    function field(window, name) {
        const item = findChild(window.card, "systemTimeLocale" + name);
        verify(item !== null, name);
        return item;
    }
    function openWindow(width = 720, mirrored = false) {
        const window = createTemporaryObject(fixture, testCase, {width, mirrored});
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        tryVerify(() => field(window, "Selector").width > 0);
        waitForPolish(window.card.contentItem);
        wait(0);
        return window;
    }
    function cleanup() { ShellTheme.previewMode = ""; }

    function test_suggestsOnlyInstalledFormatsWithoutWriting() {
        const window = openWindow();
        const picker = field(window, "Selector");
        const apply = field(window, "Apply");
        const current = field(window, "Current");
        compare(picker.currentValue, "en_US.UTF-8");
        verify(current.text.includes("en_US.utf8") && current.text.includes("language"));
        verify(!apply.enabled);
        window.card.personalLocale = "en-GB";
        compare(picker.currentValue, "en_GB.UTF-8");
        compare(field(window, "Preview").text, "Example · 31/12/2026 17:30");
        verify(apply.enabled);
        window.card.personalLocale = "fr";
        compare(picker.currentValue, "en_US.UTF-8");
        verify(!apply.enabled);
        window.service.currentLocale = "ko_KR.UTF-8";
        compare(picker.currentIndex, -1);
        verify(!apply.enabled);
        compare(window.service.calls, []);
    }

    function test_explicitKeyboardApplyWaitsForReadback() {
        const window = openWindow();
        const picker = field(window, "Selector");
        const apply = field(window, "Apply");
        const notice = field(window, "Notice");
        picker.forceActiveFocus();
        tryCompare(picker, "activeFocus", true);
        keyClick(Qt.Key_Down);
        compare(picker.currentValue, "de_DE.UTF-8");
        compare(window.service.calls, []);
        verify(apply.enabled);
        apply.forceActiveFocus();
        keyClick(Qt.Key_Space);
        compare(window.service.calls, ["de_DE.UTF-8"]);
        verify(!apply.enabled && !picker.enabled && !field(window, "Refresh").enabled);
        verify(!notice.visible);
        window.service.currentLocale = "de_DE.UTF-8";
        window.service.inherited = false;
        window.service.busy = false;
        verify(!notice.visible && !apply.enabled);
        window.service.applied();
        verify(notice.visible && notice.text.includes("sign in"));
        verify(field(window, "Current").text.includes("de_DE.UTF-8"));
        compare(window.card.personalLocale, "");
        compare(window.service.calls, ["de_DE.UTF-8"]);
    }

    function test_refreshKeepsExplicitChoiceOrRequiresReselection() {
        const window = openWindow();
        const picker = field(window, "Selector");
        picker.forceActiveFocus();
        tryCompare(picker, "activeFocus", true);
        keyClick(Qt.Key_Down);
        window.card.personalLocale = "en-GB";
        compare(picker.currentValue, "de_DE.UTF-8");
        mouseClick(field(window, "Refresh"));
        const options = window.service.choices;
        window.service.choices = [options[1], options[0]];
        window.service.busy = false;
        compare(picker.currentIndex, 0);
        compare(picker.currentValue, "de_DE.UTF-8");
        window.service.choices = [options[0], options[2]];
        compare(picker.currentIndex, -1);
        verify(!field(window, "Apply").enabled && field(window, "Notice").visible);
        compare(window.service.calls, ["refresh"]);
    }

    function test_popupSelectionIsOnlyAPreview() {
        const window = openWindow(320, true);
        const picker = field(window, "Selector");
        mouseClick(picker);
        tryCompare(picker.popup, "opened", true);
        const list = picker.popup.contentItem;
        tryVerify(() => list.itemAtIndex(2) !== null);
        const option = list.itemAtIndex(2);
        compare(option.text, window.service.choices[2].label);
        verify(option.contentItem.paintedHeight <= option.contentItem.height + 1);
        mouseClick(option);
        tryCompare(picker.popup, "visible", false);
        compare(picker.currentValue, "en_GB.UTF-8");
        compare(field(window, "Preview").text, "Example · 31/12/2026 17:30");
        compare(window.service.calls, []);
    }

    function test_unavailableOrRejectedChangesRemainRecoverable() {
        const window = openWindow();
        const picker = field(window, "Selector");
        const apply = field(window, "Apply");
        const error = field(window, "Error");
        window.card.personalLocale = "de";
        mouseClick(apply);
        window.service.busy = false;
        window.service.errorText = "Authorization denied";
        verify(error.visible && !field(window, "Notice").visible);
        compare(window.service.currentLocale, "en_US.utf8");
        compare(window.card.personalLocale, "de");
        window.service.ready = false;
        verify(!picker.enabled && !apply.enabled && field(window, "Refresh").enabled);
        window.service.choices = [];
        window.service.errorText = "";
        window.service.ready = true;
        verify(!picker.enabled && !apply.enabled && field(window, "Notice").visible);
        compare(window.service.calls, ["de_DE.UTF-8"]);
    }

    function test_narrowCard_data() {
        return [{tag: "dark-rtl", mode: "dark", mirrored: true},
                {tag: "light-ltr", mode: "light", mirrored: false}];
    }
    function test_narrowCard(data) {
        ShellTheme.previewMode = data.mode;
        const window = openWindow(304, data.mirrored);
        const card = window.card;
        card.personalLocale = "en-GB";
        window.service.errorText = "The system format changed while the prompt was open. Review the current format and try again.";
        waitForPolish(card.contentItem);
        waitForPolish(field(window, "Selector"));
        for (const name of ["Current", "Refresh", "Selector", "Preview", "Apply", "Error"]) {
            const item = field(window, name);
            const p = item.mapToItem(card, 0, 0);
            verify(item.visible && item.width > 0 && p.x >= 0 && p.x + item.width <= card.width + 1, name);
            verify(p.y >= 0 && p.y + item.height <= card.height + 1, name);
        }
        const text = field(window, "Selector").contentItem;
        verify(text.paintedHeight <= text.height + 1);
        verify(text.paintedWidth <= text.width - text.leftPadding - text.rightPadding + 1);
        const preview = field(window, "Preview");
        verify(preview.y + preview.height <= field(window, "Apply").y);
        compare(window.service.calls, []);
    }
}
