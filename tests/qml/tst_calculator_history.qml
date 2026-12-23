pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calculatord" as Calculator

TestCase {
    id: test
    name: "CalculatorHistory"
    when: windowShown

    Component {
        id: application
        ApplicationWindow {
            id: window
            width: 420
            height: 540
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias page: page
            property alias model: model
            property int returns: 0

            QtObject {
                id: model
                property var history: [
                    {expression: "17×4", result: "68", approximate: false},
                    {expression: "1÷3", result: "0.3333333333333333", approximate: true}
                ]
                property bool rememberHistory: false
                property string historyError: ""
                property bool writable: true
                property string expression: ""
                property string clipboard: ""

                function setRememberHistory(enabled) {
                    if (!writable) {
                        historyError = "Could not save <settings>";
                        return false;
                    }
                    historyError = "";
                    rememberHistory = enabled;
                    return true;
                }
                function copyEntry(index) {
                    clipboard = history[index].result;
                    return true;
                }
                function restoreEntry(index, result) {
                    expression = result ? history[index].result : history[index].expression;
                    return true;
                }
                function removeEntry(index) {
                    history = history.filter((_, n) => n !== index);
                    return true;
                }
                function clearHistory() {
                    history = [];
                    return true;
                }
            }

            Calculator.HistoryPage {
                id: page
                anchors.fill: parent
                focus: true
                calculator: model
                onReturnRequested: ++window.returns
            }
        }
    }

    function open(properties = {}) {
        const win = createTemporaryObject(application, null, properties);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.page, 100);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.page, "history" + suffix);
        verify(control, suffix);
        return control;
    }

    function test_sessionAndPersistence() {
        const win = open();
        const remember = item(win, "Remember");
        verify(!remember.checked);
        mouseClick(remember);
        verify(win.model.rememberHistory);
        win.model.writable = false;
        mouseClick(remember);
        verify(remember.checked && win.model.rememberHistory);
        verify(item(win, "Error").visible);
        compare(item(win, "Error").textFormat, Text.PlainText);
        win.model.writable = true;
        mouseClick(remember);
        verify(!remember.checked && !win.model.rememberHistory);
        verify(!item(win, "Error").visible);
        compare(win.model.history.length, 2);
    }

    function test_reuseAndRemove() {
        const win = open();
        mouseClick(item(win, "Edit0"));
        compare(win.model.expression, "17×4");
        compare(win.returns, 1);
        mouseClick(item(win, "Use0"));
        compare(win.model.expression, "68");
        compare(win.returns, 2);
        mouseClick(item(win, "Copy0"));
        compare(win.model.clipboard, "68");
        compare(item(win, "Copy0").text, "Copied");
        mouseClick(item(win, "Remove0"));
        compare(win.model.history.length, 1);
        tryVerify(() => !!item(win, "List").itemAtIndex(0));
        mouseClick(item(win, "Copy0"));
        compare(win.model.clipboard, "0.3333333333333333");
    }

    function test_historyContext() {
        const win = open({width: 328, height: 438});
        verify(!item(win, "Context0").visible);
        win.model.history = [
            {expression: "cos(0)", result: "1", approximate: false, degrees: true, precision: 16},
            {expression: "asin (1)", result: "1.570796327", approximate: true, degrees: false, precision: 10}
        ];
        tryCompare(item(win, "Context0"), "text", "DEG");
        compare(item(win, "Context1").text, "RAD · 10 digits");
        mouseClick(item(win, "Edit1"));
        compare(win.model.expression, "asin (1)");
    }

    function test_keyboard() {
        const win = open();
        const list = item(win, "List");
        list.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Down);
        compare(list.currentIndex, 1);
        keyClick(Qt.Key_C, Qt.ControlModifier);
        compare(win.model.clipboard, "0.3333333333333333");
        keyClick(Qt.Key_Return);
        compare(win.model.expression, "1÷3");
        compare(win.returns, 1);
        keyClick(Qt.Key_Delete);
        compare(win.model.history.length, 1);
        keyClick(Qt.Key_Escape);
        compare(win.returns, 2);
    }

    function test_confirmClear() {
        const win = open();
        const confirm = findChild(win, "historyConfirm");
        verify(confirm);
        mouseClick(item(win, "Clear"));
        tryCompare(confirm, "opened", true);
        compare(win.model.history.length, 2);
        keyClick(Qt.Key_Escape);
        tryCompare(confirm, "visible", false);
        compare(win.model.history.length, 2);
        mouseClick(item(win, "Clear"));
        tryCompare(confirm, "opened", true);
        confirm.standardButton(Dialog.Discard).click();
        tryCompare(win.model.history, "length", 0);
        verify(item(win, "Empty").visible);
        verify(!item(win, "Clear").enabled);
    }

    function test_styles_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_styles(data) {
        ControlMetrics.active = true;
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        const win = open({width: 328, height: 438});
        win.model.history = Array.from({length: 100}, (_, i) =>
            ({expression: "1+".repeat(510) + i, result: "1.123456789012345678901234567890123e+123", approximate: true}));
        const list = item(win, "List");
        tryCompare(list, "count", 100);
        tryVerify(() => !!list.itemAtIndex(0));
        for (const id of ["Edit0", "Use0", "Copy0", "Remove0"]) {
            const button = item(win, id);
            const pos = button.mapToItem(win.page, 0, 0);
            verify(pos.x >= 0 && pos.x + button.width <= win.width, id);
            verify(pos.y >= 0 && pos.y + button.height <= win.height, id);
            verify(button.width >= button.contentItem.implicitWidth, id);
            verify(!!button.Accessible.name);
        }
        list.positionViewAtEnd();
        tryVerify(() => !!list.itemAtIndex(99));
        mouseClick(item(win, "Use99"));
        compare(win.model.expression, win.model.history[99].result);
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
