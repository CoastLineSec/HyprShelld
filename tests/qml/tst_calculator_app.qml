pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calculatord" as Calculator

TestCase {
    id: test
    name: "CalculatorApp"
    when: windowShown

    Component {
        id: app
        ApplicationWindow {
            width: 420
            height: 540
            visible: true
            color: ShellTheme.canvas
            palette: ShellPalette {}
            property alias page: page
            property alias model: model

            QtObject {
                id: model
                property string expression: ""
                property string result: ""
                property string decimalPoint: "."
                property string error: ""
                property string clipboard: ""
                property string memory: ""
                property bool degrees: true
                property string lastCommand: ""
                function memoryCommand(action) {
                    lastCommand = action;
                    if (action === "recall")
                        expression = memory;
                    else if (action === "clear")
                        memory = "";
                    else if (action === "store")
                        memory = result;
                    return true;
                }
                property bool approximate: false
                property bool evaluated: false
                property int evaluations: 0

                onExpressionChanged: {
                    evaluated = false;
                    error = "";
                    result = expression === "2+3" ? "5" : expression === "5×4" ? "20" : "";
                }
                function copyResult() { clipboard = result; }
                function pasteText() { return clipboard; }
                function clear() { expression = ""; }
                function calculate() {
                    ++evaluations;
                    evaluated = !!result;
                    if (!evaluated)
                        error = "Invalid calculation";
                    return evaluated;
                }
            }

            Calculator.StandardPage {
                id: page
                anchors.fill: parent
                calculator: model
            }
        }
    }

    function open(properties = {}) {
        const win = createTemporaryObject(app, null, properties);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.page, 100);
        tryVerify(() => item(win, "Expression").activeFocus);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.page, "calculator" + suffix);
        verify(control, suffix);
        return control;
    }

    function test_basicKeysAndExactClipboard() {
        const win = open({width: 328, height: 442});
        win.page.extraKeys = false;
        waitForRendering(win.page);
        verify(!item(win, "Memory_store").visible);
        verify(!item(win, "Square").visible);
        for (const key of ["2", "Plus", "3", "Erase"])
            mouseClick(item(win, key));
        compare(win.model.expression, "2+");
        win.model.result = "12345678901234567890.01";
        keyClick(Qt.Key_C, Qt.ControlModifier);
        compare(win.model.clipboard, "12345678901234567890.01");
        win.page.extraKeys = true;
        verify(item(win, "Memory_store").visible);
        verify(item(win, "Square").visible);
    }

    function test_livePreviewAndContinue() {
        const win = open();
        for (const suffix of ["2", "Plus", "3"])
            mouseClick(item(win, suffix));
        compare(win.model.expression, "2+3");
        compare(item(win, "Result").text, "5");
        compare(win.model.evaluations, 0);
        mouseClick(item(win, "Equals"));
        compare(win.model.evaluations, 1);
        verify(win.model.evaluated);
        mouseClick(item(win, "Multiply"));
        mouseClick(item(win, "4"));
        compare(win.model.expression, "5×4");
        keyClick(Qt.Key_Return);
        compare(win.model.evaluations, 2);
        keyClick(Qt.Key_C, Qt.ControlModifier);
        compare(win.model.clipboard, "20");
        keyClick(Qt.Key_9);
        compare(win.model.expression, "9");
        keyClick(Qt.Key_Escape);
        compare(win.model.expression, "");
    }

    function test_keyboardAndUndo() {
        const win = open();
        const field = item(win, "Expression");
        keyClick(Qt.Key_2, Qt.KeypadModifier);
        keyClick(Qt.Key_Plus, Qt.KeypadModifier);
        keyClick(Qt.Key_3, Qt.KeypadModifier);
        compare(win.model.expression, "2+3");
        keyClick(Qt.Key_Enter, Qt.KeypadModifier);
        verify(win.model.evaluated);
        compare(win.model.evaluations, 1);
        keyClick(Qt.Key_Asterisk);
        keyClick(Qt.Key_4);
        compare(win.model.expression, "5×4");
        keyClick(Qt.Key_Equal);
        compare(win.model.evaluations, 2);
        keyClick(Qt.Key_Left);
        keyClick(Qt.Key_Backspace);
        compare(win.model.expression, "54");
        keyClick(Qt.Key_Z, Qt.ControlModifier);
        compare(win.model.expression, "5×4");
        keyClick(Qt.Key_A, Qt.ControlModifier);
        compare(field.selectedText, "5×4");
        mouseClick(item(win, "7"));
        compare(win.model.expression, "7");
        mouseClick(item(win, "Erase"));
        compare(win.model.expression, "");
    }

    function test_editSelectionAndOperators() {
        const win = open();
        const field = item(win, "Expression");
        win.model.expression = "8+144";
        compare(field.text, win.model.expression);
        field.select(2, 5);
        mouseClick(item(win, "Root"));
        compare(win.model.expression, "8+sqrt(144)");
        mouseClick(item(win, "Square"));
        compare(win.model.expression, "8+(sqrt(144))^2");
        win.model.expression = "8+2";
        mouseClick(item(win, "Sign"));
        compare(win.model.expression, "8+-(2)");
        win.model.expression = "1.25e-3";
        mouseClick(item(win, "Inverse"));
        compare(win.model.expression, "1/(1.25e-3)");
        win.model.expression = "8÷2";
        mouseClick(item(win, "Inverse"));
        compare(win.model.expression, "8÷(1/(2))");
        win.model.expression = "8 + 4 ";
        mouseClick(item(win, "Root"));
        compare(win.model.expression, "8 + sqrt(4) ");
        win.model.expression = "8+√(4)";
        mouseClick(item(win, "Sign"));
        compare(win.model.expression, "8+-(√(4))");
        mouseClick(item(win, "Clear"));
        mouseClick(item(win, "Root"));
        mouseClick(item(win, "9"));
        compare(win.model.expression, "sqrt(9)");
        mouseClick(item(win, "Clear"));
        win.model.decimalPoint = ",";
        mouseClick(item(win, "2"));
        keyClick(Qt.Key_Period, Qt.KeypadModifier);
        mouseClick(item(win, "7"));
        compare(win.model.expression, "2,7");
    }

    function test_closingParentheses() {
        const win = open();
        win.page.scientific = true;
        waitForRendering(win.page, 100);
        for (const suffix of ["Function_sin", "3", "0", "Right", "Plus", "1"])
            mouseClick(item(win, suffix));
        compare(win.model.expression, "sin(30)+1");
        for (const suffix of ["Clear", "Root", "9"])
            mouseClick(item(win, suffix));
        keyClick(Qt.Key_ParenRight);
        keyClick(Qt.Key_Plus);
        keyClick(Qt.Key_2);
        compare(win.model.expression, "sqrt(9)+2");
        win.model.expression = "(1+2";
        keyClick(Qt.Key_ParenRight);
        compare(win.model.expression, "(1+2)");
    }

    function test_scientificKeys() {
        const win = open();
        const angle = item(win, "Angle");
        verify(!angle.visible);
        win.page.scientific = true;
        waitForRendering(win.page, 100);
        verify(angle.visible);
        compare(angle.text, "DEG");
        for (const suffix of ["Function_sin", "3", "0"])
            mouseClick(item(win, suffix));
        compare(win.model.expression, "sin(30)");
        mouseClick(angle);
        verify(!win.model.degrees);
        compare(angle.text, "RAD");
        compare(win.model.expression, "sin(30)");
        mouseClick(angle);
        verify(win.model.degrees);
        for (const op of ["sin", "cos", "tan", "asin", "acos", "atan", "ln", "log", "exp", "abs"]) {
            win.model.expression = "6+pi";
            mouseClick(item(win, "Function_" + op));
            compare(win.model.expression, "6+" + op + "(pi)");
        }
        for (const suffix of ["Clear", "Function_pi", "Function_cos", "Plus", "Function_e", "Function_ln"])
            mouseClick(item(win, suffix));
        compare(win.model.expression, "cos(π)+ln(e)");
        win.model.expression = "2+3";
        mouseClick(item(win, "Equals"));
        mouseClick(item(win, "Function_factorial"));
        compare(win.model.expression, "5!");
        mouseClick(item(win, "Function_log"));
        compare(win.model.expression, "log(5!)");
        win.model.expression = "2+3";
        item(win, "Expression").selectAll();
        mouseClick(item(win, "Function_factorial"));
        compare(win.model.expression, "(2+3)!");
        win.page.scientific = false;
        verify(!angle.visible);
        compare(win.model.expression, "(2+3)!");
    }

    function test_pasteGuardsAndCopy() {
        const win = open();
        const model = win.model;
        model.expression = "89";
        keyClick(Qt.Key_A, Qt.ControlModifier);
        for (const pasted of ["2\n3", "7".repeat(1025), "", "2\u20293"]) {
            model.clipboard = pasted;
            keyClick(Qt.Key_V, Qt.ControlModifier);
            compare(model.expression, "89");
            verify(win.page.problem.length > 0);
        }
        model.clipboard = "2+3";
        keyClick(Qt.Key_V, Qt.ControlModifier);
        compare(model.expression, "2+3");
        compare(win.page.problem, "");
        mouseClick(item(win, "Copy"));
        compare(model.clipboard, "5");
        model.expression = "4".repeat(1023);
        model.clipboard = "22";
        item(win, "Expression").forceActiveFocus();
        keyClick(Qt.Key_V, Qt.ControlModifier);
        compare(model.expression.length, 1023);
        verify(win.page.problem.length > 0);
    }

    function test_memoryCommands() {
        const win = open();
        const store = item(win, "Memory_store");
        const recall = item(win, "Memory_recall");
        const clear = item(win, "Memory_clear");
        verify(!store.enabled && !recall.enabled && !clear.enabled);
        win.model.expression = "2+3";
        verify(store.enabled);
        mouseClick(store);
        compare(win.model.memory, "5");
        verify(recall.enabled && clear.enabled);
        for (const action of ["add", "subtract"]) {
            mouseClick(item(win, "Memory_" + action));
            compare(win.model.lastCommand, action);
        }
        mouseClick(item(win, "Clear"));
        verify(recall.enabled && !store.enabled);
        mouseClick(recall);
        compare(item(win, "Expression").text, "5");
        verify(item(win, "Expression").activeFocus);
        keyClick(Qt.Key_A, Qt.ControlModifier);
        keyClick(Qt.Key_V, Qt.ControlModifier);
        verify(!!win.page.problem);
        mouseClick(recall);
        compare(win.page.problem, "");
        compare(item(win, "Expression").selectedText, "");
        keyClick(Qt.Key_Plus);
        compare(win.model.expression, "5+");
        item(win, "Expression").cursorPosition = 0;
        win.page.finishRestore();
        compare(item(win, "Expression").cursorPosition, 2);
        mouseClick(clear);
        verify(!recall.enabled && !clear.enabled);
    }

    function test_errorRecovery() {
        const win = open();
        win.model.expression = "2+";
        keyClick(Qt.Key_Return);
        compare(item(win, "Result").text, "Invalid calculation");
        verify(!item(win, "Copy").enabled);
        keyClick(Qt.Key_3);
        compare(item(win, "Result").text, "5");
        win.model.approximate = true;
        compare(item(win, "Result").text, "≈ 5");
    }

    function test_styles_data() {
        const cases = [];
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            cases.push({tag: style, style, scientific: false});
            cases.push({tag: style + "-scientific", style, scientific: true});
        }
        return cases;
    }
    function test_styles(data) {
        ControlMetrics.active = true;
        ShellTheme.appearanceProvider = {controlStyle: data.style, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        const win = open({width: 328, height: 438});
        win.page.scientific = data.scientific;
        win.model.expression = "1/7";
        win.model.approximate = true;
        win.model.result = "-1.428571428571428571428571428571429e-4096";
        for (const [width, height] of [[328,438], [420,540], [700,680]]) {
            win.width = width;
            win.height = height;
            waitForRendering(win.page, 100);
            const keys = ["Expression", "Copy", "Result", "Memory_recall", "Memory_subtract", "Clear", "Erase", "Divide", "0", "Equals"];
            if (data.scientific)
                keys.push("Angle", "Function_atan", "Function_acos", "Function_pi", "Function_factorial");
            for (const id of keys) {
                const child = item(win, id);
                const pos = child.mapToItem(win.page, 0, 0);
                verify(pos.x >= 0 && pos.x + child.width <= width + 1, id + " width");
                verify(pos.y >= 0 && pos.y + child.height <= height + 1, id + " height");
                verify(child.width > 30 && child.height >= 30, id + " size " + child.width + "×" + child.height);
                if (id.startsWith("Function_") || id === "Angle")
                    verify(child.width > child.contentItem.implicitWidth, id + " label");
            }
            const result = item(win, "Result");
            verify(!result.truncated);
            verify(result.contentWidth <= result.width + 1);
            verify(result.contentHeight <= result.height + 1);
            verify(item(win, "Equals").Accessible.name.length > 0);
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
