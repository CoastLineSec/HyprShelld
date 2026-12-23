pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/calculatord" as Calculator

TestCase {
    id: test
    name: "CalculatorConverter"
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
                property string result: ""
                property int precision: 16
                property string clipboard: ""
                function copyNumber(value) {
                    clipboard = value;
                    return true;
                }
                function pasteText() { return clipboard; }
                property QtObject units: QtObject {
                    property var categories: ["Length", "Temperature"]
                    function units(category) {
                        return category === 0 ? ["Metres (m)", "Feet (ft)", "Inches (in)"]
                            : ["Celsius (°C)", "Fahrenheit (°F)"];
                    }
                    function convert(category, source, target, input, digits) {
                        if (isNaN(Number(input)))
                            return {error: "Enter a number."};
                        if (source === target)
                            return {value: input};
                        if (category === 1)
                            return {value: String(Number(input) * 1.8 + 32)};
                        return {value: source === 1 ? "0.3048" : digits === 10 ? "3.280839895"
                            : digits === 34 ? "3.280839895013123359580052493438320" : "3.280839895013123",
                            approximate: source !== 1};
                    }
                }
            }

            Calculator.ConverterPage {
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
        tryVerify(() => item(win, "Input").activeFocus);
        return win;
    }

    function item(win, suffix) {
        const control = findChild(win.page, "converter" + suffix);
        verify(control, suffix);
        return control;
    }

    function test_live() {
        const win = open();
        compare(item(win, "Category").currentText, "Length");
        compare(item(win, "From").currentIndex, 0);
        compare(item(win, "To").currentIndex, 1);
        compare(item(win, "Input").text, "1");
        compare(item(win, "Result").text, "≈ 3.280839895013123");
        win.model.precision = 10;
        compare(item(win, "Result").text, "≈ 3.280839895");
        mouseClick(item(win, "Copy"));
        compare(win.model.clipboard, "3.280839895");
        mouseClick(item(win, "Swap"));
        compare(item(win, "Result").text, "0.3048");
        compare(item(win, "Input").text, "1");
        compare(item(win, "Copy").text, "Copy");
        mouseClick(item(win, "Use"));
        compare(win.requested, "0.3048");
    }

    function test_keyboard() {
        const win = open();
        keyClick(Qt.Key_S, Qt.ControlModifier);
        compare(item(win, "From").currentIndex, 1);
        compare(item(win, "To").currentIndex, 0);
        item(win, "Category").forceActiveFocus();
        keyClick(Qt.Key_Down);
        compare(item(win, "Category").currentText, "Temperature");
        compare(item(win, "From").currentIndex, 0);
        compare(item(win, "To").currentIndex, 1);
        compare(item(win, "From").currentText, "Celsius (°C)");
        keyClick(Qt.Key_0);
        compare(item(win, "Result").text, "32");
        keyClick(Qt.Key_C, Qt.ControlModifier);
        compare(win.model.clipboard, "32");
        keyClick(Qt.Key_Return);
        compare(win.requested, "32");
        keyClick(Qt.Key_Escape);
        compare(item(win, "Input").text, "");
        compare(win.page.problem, "");
        verify(!item(win, "Use").enabled);
        verify(!item(win, "Copy").enabled);
    }

    function test_errorsAndImport() {
        const win = open();
        verify(!item(win, "Import").enabled);
        const field = item(win, "Input");
        for (const invalid of ["2\n3", "7".repeat(257), "", "2\u20293"]) {
            win.model.clipboard = invalid;
            keyClick(Qt.Key_V, Qt.ControlModifier);
            compare(field.text, "1");
            verify(!!win.page.problem);
            verify(!item(win, "Copy").enabled);
        }
        win.model.clipboard = "hello";
        keyClick(Qt.Key_V, Qt.ControlModifier);
        compare(item(win, "Result").text, "Enter a number.");
        verify(!item(win, "Use").enabled);
        keyClick(Qt.Key_Return);
        compare(win.requested, "");
        win.model.result = "42";
        mouseClick(item(win, "Import"));
        compare(field.text, "42");
        verify(field.activeFocus);
        verify(item(win, "Use").enabled);
        item(win, "To").currentIndex = 0;
        compare(item(win, "Result").text, "42");
    }

    function test_styles_data() {
        return ["fluid", "structured", "precise", "simple"].map(tag => ({tag}));
    }
    function test_styles(data) {
        ControlMetrics.active = true;
        ShellTheme.appearanceProvider = {controlStyle: data.tag, appearanceMode: "light",
            appearanceAutomationSource: "desktop", scheduledAppearanceMode: ""};
        const win = open({width: 328, height: 438});
        win.model.precision = 34;
        for (const [width, height] of [[328,438], [424,550], [700,680]]) {
            win.width = width;
            win.height = height;
            waitForRendering(win.page, 100);
            let previous = 0;
            for (const id of ["Category", "Import", "From", "Input", "Swap", "Copy", "To", "Result", "Use"]) {
                const child = item(win, id);
                const pos = child.mapToItem(win.page, 0, 0);
                verify(pos.x >= 0 && pos.x + child.width <= width + 1, id + " width");
                verify(pos.y >= previous && pos.y + child.height <= height + 1, id + " overlap");
                verify(child.width > 30 && child.height >= 28, id + " size " + child.width + "×" + child.height);
                previous = pos.y + child.height;
            }
            const result = item(win, "Result");
            verify(!result.truncated);
            verify(result.contentWidth <= result.width + 1);
            verify(result.contentHeight <= result.height + 1);
        }
    }

    function cleanup() {
        ShellTheme.appearanceProvider = null;
        ControlMetrics.active = false;
    }
}
