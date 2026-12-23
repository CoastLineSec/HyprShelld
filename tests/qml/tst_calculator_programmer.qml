pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calculatord" as Calculator

TestCase {
    id: test
    name: "CalculatorProgrammer"
    when: windowShown

    Component {
        id: application
        ApplicationWindow {
            id: window
            width: 424
            height: 550
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias page: page
            property alias model: model
            property string requested: ""

            QtObject {
                id: model
                property string clipboard: ""
                function copyWord(value) {
                    clipboard = value;
                    return true;
                }
                function pasteText() { return clipboard; }
                property QtObject programmer: QtObject {
                    function compute(left, op, right, base, width, signedMode) {
                        if (typeof left !== "string" || typeof right !== "string" || left === "invalid")
                            return {error: "Invalid input"};
                        const full = left === "18446744073709551615" || left === "FFFFFFFFFFFFFFFF"
                            || left === "0xFFFFFFFFFFFFFFFF" || left === "-1" || left === "1".repeat(64);
                        let value = full ? "full" : left;
                        if (op === "TOGGLE" && right === "0" && left === "0")
                            value = "1";
                        else if (op === "TOGGLE" && right === "63" && left === "1")
                            value = "9223372036854775809";
                        else if (op === "OR" && left === "1" && right === "2")
                            value = "3";
                        else if (op === "+" && left === "3" && right === "2")
                            value = "5";
                        else if (op === "SHL" && left === "5" && right === "10")
                            value = "5120";
                        if (value === "9223372036854775809")
                            return {value, decimal: value, hex: "8000000000000001", octal: "1000000000000000000001",
                                binary: "1" + "0".repeat(62) + "1", error: ""};
                        if (value === "5120")
                            return {value: base === 16 ? "1400" : value, decimal: value, hex: "1400", octal: "12000",
                                binary: "0".repeat(19) + "1010000000000", error: ""};
                        const all = value === "full";
                        const result = {
                            decimal: all ? (signedMode ? "-1" : "18446744073709551615") : value,
                            hex: all ? "FFFFFFFFFFFFFFFF" : value,
                            octal: all ? "1777777777777777777777" : value,
                            binary: all ? "1".repeat(width) : "0".repeat(width - 1) + (value === "1" ? "1" : "0"),
                            error: ""
                        };
                        result.value = base === 16 ? result.hex : base === 8 ? result.octal
                            : base === 2 ? result.binary : result.decimal;
                        return result;
                    }
                }
            }

            Calculator.ProgrammerPage {
                id: page
                anchors.fill: parent
                focus: true
                calculator: model
                onUseRequested: value => window.requested = value
            }
        }
    }

    function open(properties = {}) {
        const win = createTemporaryObject(application, null, properties);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.page, 100);
        win.page.edit();
        tryVerify(() => item(win, "Left").activeFocus);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.page, "word" + suffix);
        verify(control, suffix);
        return control;
    }

    function test_live() {
        const win = open();
        compare(win.page.bits, 32);
        compare(win.page.base, 10);
        item(win, "Size").currentIndex = 3;
        const full = "18446744073709551615";
        const input = item(win, "Left");
        input.text = full;
        compare(item(win, "Result_hex").text, "FFFFFFFFFFFFFFFF");
        mouseClick(item(win, "Base_hex"));
        compare(input.text, "FFFFFFFFFFFFFFFF");
        input.text = "0xFFFFFFFFFFFFFFFF";
        mouseClick(item(win, "Base_binary"));
        compare(input.text, "1".repeat(64));
        mouseClick(item(win, "Base_decimal"));
        compare(input.text, full);
        for (const key of ["decimal", "octal", "hex", "binary"]) {
            mouseClick(item(win, "Copy_" + key));
            compare(win.model.clipboard, win.page.word[key]);
        }
        mouseClick(item(win, "Use"));
        compare(win.requested, full);
        item(win, "Sign").forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(input.text, "-1");
        mouseClick(item(win, "Use"));
        compare(win.requested, "-1");
    }

    function test_operations() {
        const win = open();
        keyClick(Qt.Key_1);
        keyClick(Qt.Key_Bar);
        compare(win.page.op, "OR");
        verify(item(win, "Right").activeFocus);
        keyClick(Qt.Key_2);
        compare(win.page.word.value, "3");
        keyClick(Qt.Key_Return);
        compare(item(win, "Left").text, "3");
        compare(win.page.op, "");
        keyClick(Qt.Key_Plus);
        compare(win.page.op, "+");
        compare(item(win, "Left").text, "3");
        keyClick(Qt.Key_2);
        keyClick(Qt.Key_Return);
        keyClick(Qt.Key_Minus);
        compare(win.page.op, "-");
        item(win, "Operation").currentIndex = 5;
        item(win, "Right").text = "10";
        mouseClick(item(win, "Base_hex"));
        compare(item(win, "Right").text, "10");
        mouseClick(item(win, "Equals"));
        compare(item(win, "Left").text, "1400");
        keyClick(Qt.Key_Escape);
        compare(item(win, "Left").text, "0");
    }

    function test_changeOperation() {
        const win = open();
        const operation = item(win, "Operation");
        item(win, "Left").text = "15";
        win.page.selectOperation(1);
        item(win, "Right").text = "3";
        operation.forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(win.page.op, "OR");
        compare(item(win, "Right").selectedText, "3");
        win.page.selectOperation(5);
        compare(item(win, "Right").text, "");
        item(win, "Right").text = "4";
        win.page.selectOperation(6);
        compare(item(win, "Right").text, "4");
        win.page.selectOperation(3);
        compare(item(win, "Right").text, "");
    }

    function test_invalid() {
        const win = open();
        for (const value of ["1".repeat(67), "2\n3", ""]) {
            win.model.clipboard = value;
            keyClick(Qt.Key_V, Qt.ControlModifier);
            compare(item(win, "Left").text, "0");
            verify(!!win.page.problem);
        }
        item(win, "Left").text = "invalid";
        compare(item(win, "Status").text, "Invalid input");
        verify(!item(win, "Use").enabled);
        verify(!item(win, "Copy_decimal").enabled);
        verify(!item(win, "Bits").enabled);
        mouseClick(item(win, "Clear"));
        verify(item(win, "Bits").enabled);
    }

    function test_styles_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_styles(data) {
        ControlMetrics.active = true;
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        const win = open({width: 328, height: 438});
        item(win, "Size").currentIndex = 3;
        item(win, "Left").text = "18446744073709551615";
        for (const [width, height] of [[328,438], [424,550]]) {
            win.width = width;
            win.height = height;
            waitForRendering(win.page, 100);
            for (const key of ["decimal", "octal", "hex", "binary"]) {
                const child = item(win, "Result_" + key);
                verify(!child.truncated, key);
                verify(child.contentWidth <= child.width + 1, key + " width");
                verify(child.contentHeight <= child.height + 1, key + " height");
            }
        }
        win.width = 328;
        win.height = 438;
        waitForRendering(win.page, 100);
        mouseClick(item(win, "Clear"));
        const editor = item(win, "Editor");
        mouseClick(item(win, "Bits"));
        tryCompare(editor, "opened", true);
        tryCompare(editor, "reveal", 1);
        waitForRendering(editor.contentItem, 100);
        verify(editor.height <= win.height, "dialog height " + editor.height);
        mouseClick(findChild(editor.contentItem, "wordBit_0"));
        compare(item(win, "Left").text, "1");
        mouseClick(findChild(editor.contentItem, "wordBit_63"));
        compare(item(win, "Left").text, "9223372036854775809");
        compare(item(win, "Result_hex").text, "8000000000000001");
        keyClick(Qt.Key_Escape);
        tryCompare(editor, "visible", false);
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
