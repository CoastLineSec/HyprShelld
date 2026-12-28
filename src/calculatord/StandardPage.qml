pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: page
    objectName: "calculatorPage"

    required property var calculator
    property bool scientific: false
    property bool extraKeys: true
    readonly property color accent: ShellTheme.appAccent("Calculator")
    property string inputError: ""
    readonly property string problem: inputError || calculator.error
    readonly property bool canCopy: !problem && !!calculator.result
    readonly property bool continuing: calculator.evaluated && !entry.selectedText
        && entry.cursorPosition === entry.length
    readonly property int gap: !extraKeys ? 8 : Math.min(ControlMetrics.panelGap,
        scientific ? (compact ? 4 : 6) : (height < 490 ? 6 : 9))
    readonly property bool compact: width < 380 || height < 490
    focus: true

    // Group only the display. Calculations, editing and copying retain exact decimal strings.
    function displayResult(value: string): string {
        const separator = Qt.locale().groupSeparator;
        if (!separator || separator === calculator.decimalPoint || /e/i.test(value))
            return value;
        return value.replace(/^-?\d{4,}/, digits => digits.replace(/\B(?=(\d{3})+(?!\d))/g, separator));
    }

    // A shortcut can reveal several rows during the same event turn as a pointer press.
    function positionKeys() {
        body.ensurePolished();
        if (scientific)
            functions.ensurePolished();
    }

    function edit() {
        entry.forceActiveFocus(Qt.OtherFocusReason);
    }

    function finishRestore() {
        inputError = "";
        edit();
        entry.deselect();
        entry.cursorPosition = entry.length;
    }

    function sync() {
        if (entry.text !== calculator.expression) {
            inputError = "";
            entry.text = calculator.expression;
            entry.cursorPosition = entry.length;
        }
    }

    Component.onCompleted: sync()
    Connections {
        target: page.calculator
        function onExpressionChanged() { page.sync(); }
    }

    function replace(start, end, value, offset = value.length) {
        edit();
        if (entry.length - (end - start) + value.length > 1024) {
            inputError = qsTr("An expression can have up to 1,024 characters.");
            return;
        }
        inputError = "";
        if (end > start)
            entry.remove(start, end);
        if (value)
            entry.insert(start, value);
        entry.cursorPosition = start + offset;
    }

    function put(value) {
        if (value === ")" && !entry.selectedText && entry.text[entry.cursorPosition] === ")") {
            edit();
            inputError = "";
            ++entry.cursorPosition;
        } else if (continuing) {
            const next = /^[+\-−×*÷/^%!]/.test(value);
            let result = calculator.result;
            if ((value === "^" || value === "!") && result.startsWith("-"))
                result = "(" + result + ")";
            replace(0, entry.length, next ? result + value : value);
        } else {
            replace(entry.selectionStart, entry.selectionEnd, value);
        }
    }

    function paste() {
        const value = calculator.pasteText();
        if (!value || /[\r\n\u2028\u2029]/.test(value)) {
            inputError = qsTr("Paste one line of numbers and operators.");
            return;
        }
        replace(continuing ? 0 : entry.selectionStart, entry.selectionEnd, value);
    }

    function copy() {
        if (!canCopy)
            return;
        calculator.copyResult();
        copied.restart();
    }

    function clear() {
        inputError = "";
        calculator.clear();
        edit();
    }

    function evaluate() {
        edit();
        if (inputError) {
            inputError = "";
            return;
        }
        if (entry.length && calculator.calculate())
            entry.cursorPosition = entry.length;
    }

    function erase() {
        const first = entry.selectionStart;
        replace(first === entry.selectionEnd ? Math.max(0, first - 1) : first, entry.selectionEnd, "");
    }

    // Transform the selection or the last operand, preserving the rest of the expression.
    function operandStart(prefix) {
        const text = prefix.replace(/(?:\s*[%!])+$/, "");
        if (text.endsWith(")")) {
            let depth = 1;
            for (let i = text.length - 2; i >= 0; --i) {
                if (text[i] === ")")
                    ++depth;
                else if (text[i] === "(" && --depth === 0)
                    return text.slice(0, i).replace(/[a-z√∛]+\s*$/i, "").length;
            }
        }
        return text.replace(/(?:[\d.,]+(?:e[+\-−]?\d+)?|pi|π|e)$/i, "").length;
    }

    function applyUnary(operation) {
        const end = continuing || entry.selectedText ? entry.selectionEnd
            : entry.text.slice(0, entry.selectionEnd).replace(/\s+$/, "").length;
        const start = continuing ? 0 : entry.selectedText ? entry.selectionStart
            : operandStart(entry.text.slice(0, end));
        const operand = continuing ? calculator.result : entry.text.slice(start, end);
        if (operation === "sign" && !operand) {
            if (start && entry.text[start - 1] === "-" && (start === 1 || /[(+\-×÷*/^]/.test(entry.text[start - 2])))
                replace(start - 1, start, "");
            else
                replace(start, end, "-");
            return;
        }
        let prefix = operation + "(";
        let suffix = ")";
        if (operation === "inverse") {
            const nested = start > 0 || end < entry.length;
            prefix = nested ? "(1/(" : "1/(";
            suffix = nested ? "))" : ")";
        } else if (operation === "sign") {
            prefix = "-(";
        } else if (operation === "square" || operation === "factorial") {
            prefix = "(";
            suffix = operation === "square" ? ")^2" : ")!";
        }
        const value = prefix + operand + suffix;
        replace(start, end, value, operand ? value.length : prefix.length);
    }

    function key(event) {
        if (event.matches(StandardKey.Paste))
            paste();
        else if (event.matches(StandardKey.Copy) && !entry.selectedText)
            copy();
        else if (event.key === Qt.Key_Escape)
            clear();
        else if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
            return false;
        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.text === "=")
            evaluate();
        else if (event.text === "." || event.text === ",")
            put(calculator.decimalPoint);
        else if (event.text === "*" || event.text === "/")
            put(event.text === "*" ? "×" : "÷");
        else if (event.text === ")")
            put(")");
        else if (event.text && (continuing || !entry.activeFocus) && /^[0-9+\-−×÷^%!(a-zπ√∛]$/i.test(event.text))
            put(event.text);
        else
            return false;
        return true;
    }

    Keys.onPressed: event => event.accepted = page.key(event)

    Timer {
        id: copied
        interval: 1300
    }

    ColumnLayout {
        id: body
        anchors.fill: parent
        spacing: page.gap

        ShellTextField {
            id: entry
            objectName: "calculatorExpression"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: page.extraKeys ? (page.compact ? 40 : 46) : 36
            color: ShellTheme.onSurfaceMuted
            background: Rectangle {
                color: entry.hovered ? ShellTheme.selection(page.accent) : "transparent"
                radius: ControlMetrics.fieldRadius
                border.width: entry.activeFocus && (ControlMetrics.highContrast || entry.focusReason === Qt.TabFocusReason
                    || entry.focusReason === Qt.BacktabFocusReason) ? ControlMetrics.focusWidth : 0
                border.color: ControlMetrics.focusColor
            }
            LayoutMirroring.enabled: false
            horizontalAlignment: TextInput.AlignRight
            leftPadding: 12
            rightPadding: 12
            font.pixelSize: page.extraKeys ? (page.compact ? 17 : 20) : 18
            font.features: ({tnum: 1})
            placeholderText: qsTr("Enter an expression")
            Accessible.name: placeholderText
            focus: true
            selectByMouse: true
            persistentSelection: true
            validator: RegularExpressionValidator { regularExpression: /[^\r\n\p{Zl}\p{Zp}]{0,1024}/ }
            onTextChanged: {
                copied.stop();
                page.inputError = "";
                if (text !== page.calculator.expression)
                    page.calculator.expression = text;
            }
            Keys.onPressed: event => event.accepted = page.key(event)
            ContextMenu.menu: Menu {
                MenuItem {
                    text: qsTr("Cut")
                    enabled: !!entry.selectedText
                    onTriggered: entry.cut()
                }
                MenuItem {
                    text: qsTr("Copy")
                    enabled: !!entry.selectedText
                    onTriggered: entry.copy()
                }
                MenuItem {
                    text: qsTr("Paste")
                    onTriggered: page.paste()
                }
                MenuItem {
                    text: qsTr("Select all")
                    onTriggered: entry.selectAll()
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.preferredHeight: page.extraKeys ? (page.compact ? 60 : 78) : 65
            Layout.rightMargin: page.extraKeys ? 0 : 9
            Layout.topMargin: page.extraKeys ? 0 : -page.gap
            HoverHandler { id: resultHover }
            Layout.minimumHeight: 52
            ShellButton {
                objectName: "calculatorCopy"
                opacity: page.extraKeys || resultHover.hovered || visualFocus || copied.running || ControlMetrics.highContrast ? 1 : 0
                Layout.preferredWidth: 74
                horizontalPadding: 4
                focusPolicy: Qt.TabFocus
                enabled: page.canCopy
                text: copied.running ? qsTr("Copied") : qsTr("Copy")
                Accessible.name: qsTr("Copy result")
                flat: true
                onClicked: page.copy()
            }
            Label {
                objectName: "calculatorResult"
                readonly property bool longNumber: text.length > 24
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                LayoutMirroring.enabled: false
                horizontalAlignment: Text.AlignRight
                verticalAlignment: Text.AlignVCenter
                color: page.problem ? ShellTheme.error : ShellTheme.onBackground
                text: page.problem || (!page.calculator.result ? (entry.length ? "…" : "0")
                    : (page.calculator.approximate ? "≈ " : "") + page.displayResult(page.calculator.result))
                textFormat: Text.PlainText
                font.pixelSize: page.problem ? 14 : longNumber ? (page.compact ? 16 : 20)
                    : !page.extraKeys ? 60 : page.compact ? 36 : 46
                font.weight: Font.Medium
                font.features: ({tnum: 1})
                fontSizeMode: Text.Fit
                minimumPixelSize: 11
                wrapMode: page.problem ? Text.Wrap : longNumber ? Text.WrapAnywhere : Text.NoWrap
                Accessible.role: page.problem ? Accessible.AlertMessage : Accessible.StaticText
                Accessible.name: page.problem || qsTr("Result %1").arg(text)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            visible: page.extraKeys
            Layout.preferredHeight: page.compact ? 32 : 36
            spacing: page.gap
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            Repeater {
                model: [
                    {label: "MC", action: "clear", description: qsTr("Clear memory")},
                    {label: "MR", action: "recall", description: qsTr("Recall memory")},
                    {label: "MS", action: "store", description: qsTr("Store result")},
                    {label: "M+", action: "add", description: qsTr("Add result to memory")},
                    {label: "M−", action: "subtract", description: qsTr("Subtract result from memory")}
                ]
                delegate: ShellButton {
                    required property var modelData
                    readonly property bool recall: modelData.action === "recall"
                    objectName: "calculatorMemory_" + modelData.action
                    text: modelData.label
                    Layout.fillWidth: true
                    Layout.preferredWidth: 48
                    Layout.minimumWidth: 0
                    Layout.fillHeight: true
                    Layout.minimumHeight: 28
                    horizontalPadding: 2
                    focusPolicy: Qt.TabFocus
                    flat: true
                    enabled: (recall || modelData.action === "clear") ? !!page.calculator.memory : page.canCopy
                    palette.buttonText: recall && enabled ? ShellTheme.appAccent("Calculator") : ShellTheme.onSurface
                    Accessible.name: modelData.description
                    Accessible.description: recall ? page.calculator.memory : ""
                    ToolTip.text: modelData.description + (recall && enabled ? " · " + page.calculator.memory : "")
                    ToolTip.visible: hovered || visualFocus
                    ToolTip.delay: 450
                    onClicked: {
                        if (page.calculator.memoryCommand(modelData.action) && recall)
                            page.finishRestore();
                    }
                }
            }
        }

        GridLayout {
            id: functions
            visible: page.scientific
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 60 + page.gap
            Layout.preferredHeight: 76
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            columns: 7
            rowSpacing: page.gap
            columnSpacing: page.gap
            uniformCellWidths: true
            uniformCellHeights: true

            PadKey {
                name: "Angle"
                text: page.calculator.degrees ? "DEG" : "RAD"
                description: page.calculator.degrees ? qsTr("Degrees · Switch to radians")
                    : qsTr("Radians · Switch to degrees")
                operatorKey: true
                font.pixelSize: page.compact ? 13 : 15
                perform: () => {
                    page.calculator.degrees = !page.calculator.degrees;
                    page.edit();
                }
            }
            Repeater {
                model: [
                    {key: "sin", description: qsTr("Sine")},
                    {key: "cos", description: qsTr("Cosine")},
                    {key: "tan", description: qsTr("Tangent")},
                    {key: "asin", description: qsTr("Inverse sine")},
                    {key: "acos", description: qsTr("Inverse cosine")},
                    {key: "atan", description: qsTr("Inverse tangent")},
                    {key: "pi", label: "π", description: qsTr("Pi")},
                    {key: "e", description: qsTr("Euler’s number")},
                    {key: "abs", description: qsTr("Absolute value")},
                    {key: "ln", description: qsTr("Natural logarithm")},
                    {key: "log", description: qsTr("Base 10 logarithm")},
                    {key: "exp", description: qsTr("Exponential")},
                    {key: "factorial", label: "n!", description: qsTr("Factorial")}
                ]
                delegate: PadKey {
                    required property var modelData
                    name: "Function_" + modelData.key
                    text: modelData.label || modelData.key
                    description: modelData.description
                    font.pixelSize: page.compact ? 14 : 16
                    perform: () => {
                        if (modelData.key === "e" || modelData.key === "pi")
                            page.put(text);
                        else if (modelData.key === "factorial" && !entry.selectedText)
                            page.put("!");
                        else
                            page.applyUnary(modelData.key);
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.extraKeys
            Layout.minimumHeight: 32
            Layout.preferredHeight: 40
            spacing: page.gap
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            PadKey { name: "Left"; text: "("; description: qsTr("Open parenthesis") }
            PadKey { name: "Right"; text: ")"; description: qsTr("Close parenthesis") }
            PadKey { name: "Power"; text: "xʸ"; description: qsTr("Raise to power"); value: "^" }
            PadKey { name: "Inverse"; text: "1/x"; description: qsTr("Reciprocal"); perform: () => page.applyUnary("inverse") }
            PadKey { name: "Square"; text: "x²"; description: qsTr("Square"); perform: () => page.applyUnary("square") }
            PadKey { name: "Root"; text: "√x"; description: qsTr("Square root"); perform: () => page.applyUnary("sqrt") }
        }

        GridLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.preferredHeight: 240
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            columns: 4
            rowSpacing: page.gap
            columnSpacing: page.gap
            uniformCellWidths: true
            uniformCellHeights: true

            PadKey { name: "Clear"; text: qsTr("AC"); description: qsTr("Clear all"); perform: () => page.clear() }
            PadKey {
                name: "Erase"
                contentItem: ShellGlyph {
                    name: "delete"
                    size: 21
                    color: ShellTheme.isLight ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
                }
                description: qsTr("Backspace")
                autoRepeat: true
                perform: () => page.erase()
            }
            PadKey { name: "Percent"; text: "%"; description: qsTr("Percent") }
            PadKey { name: "Divide"; text: "÷"; description: qsTr("Divide"); operatorKey: true }
            PadKey { name: "7"; text: "7"; digit: true }
            PadKey { name: "8"; text: "8"; digit: true }
            PadKey { name: "9"; text: "9"; digit: true }
            PadKey { name: "Multiply"; text: "×"; description: qsTr("Multiply"); operatorKey: true }
            PadKey { name: "4"; text: "4"; digit: true }
            PadKey { name: "5"; text: "5"; digit: true }
            PadKey { name: "6"; text: "6"; digit: true }
            PadKey { name: "Minus"; text: "−"; value: "-"; description: qsTr("Subtract"); operatorKey: true }
            PadKey { name: "1"; text: "1"; digit: true }
            PadKey { name: "2"; text: "2"; digit: true }
            PadKey { name: "3"; text: "3"; digit: true }
            PadKey { name: "Plus"; text: "+"; description: qsTr("Add"); operatorKey: true }
            PadKey { name: "Sign"; text: "±"; description: qsTr("Change sign"); perform: () => page.applyUnary("sign") }
            PadKey { name: "0"; text: "0"; digit: true }
            PadKey { name: "Decimal"; text: page.calculator.decimalPoint; description: qsTr("Decimal separator") }
            PadKey { name: "Equals"; text: "="; description: qsTr("Calculate"); highlighted: true; perform: () => page.evaluate() }
        }
    }

    component PadKey: ShellButton {
        id: button
        required property string name
        property string description: text
        property string value: text
        property var perform: () => page.put(value)
        property bool digit: false
        property bool operatorKey: false
        objectName: "calculator" + name
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        Layout.minimumHeight: 0
        Layout.preferredWidth: 48
        horizontalPadding: 2
        verticalPadding: 2
        focusPolicy: Qt.TabFocus
        Accessible.name: description
        ToolTip.text: description
        ToolTip.visible: hovered && !digit && description !== text
        ToolTip.delay: 700
        font.pixelSize: operatorKey || highlighted ? (page.extraKeys ? 23 : 29) : digit ? 24 : page.extraKeys ? 16 : 19
        font.weight: Font.Medium
        readonly property bool utility: name === "Clear" || name === "Erase" || name === "Percent"
        readonly property color keyFace: {
            if (operatorKey)
                return ShellTheme.overlay(operatorInk, ShellTheme.isLight ? 0.12 : 0.21, ShellTheme.canvas);
            if (utility)
                return ShellTheme.overlay(ShellTheme.onSurface, ShellTheme.isLight ? 0.095 : 0.17, ShellTheme.canvas);
            return ShellTheme.isLight ? ShellTheme.canvas : ShellTheme.overlay(ShellTheme.onSurface, 0.087, ShellTheme.canvas);
        }
        readonly property color operatorInk: Qt.hsla((page.accent.hslHue + 0.96) % 1,
            page.accent.hslSaturation, ShellTheme.isLight ? 0.55 : 0.8, 1)
        palette.buttonText: operatorKey ? (ControlMetrics.highContrast ? ShellTheme.onSurface : operatorInk)
            : utility && ShellTheme.isLight ? ShellTheme.onSurfaceMuted : ShellTheme.onSurface
        palette.brightText: "#ffffff"
        background: Rectangle {
            implicitHeight: 40
            radius: Math.min(height / 2, ControlMetrics.fieldRadius + 5)
            border.width: button.visualFocus ? ControlMetrics.focusWidth : 1
            border.color: button.visualFocus ? ControlMetrics.focusColor
                : ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.divider
            gradient: Gradient {
                GradientStop {
                    position: 0
                    color: button.highlighted ? Qt.hsla(page.accent.hslHue, 0.9, 0.67, 1)
                        : Qt.lighter(button.keyFace, 1.025)
                }
                GradientStop {
                    position: 1
                    color: button.highlighted ? Qt.hsla((page.accent.hslHue + 0.9) % 1, 0.91, 0.62, 1)
                        : Qt.darker(button.keyFace, 1.025)
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: parent.radius
                color: ShellTheme.onSurface
                opacity: button.down ? 0.17 : button.hovered ? 0.085 : 0
                Behavior on opacity { NumberAnimation { duration: ControlMetrics.feedbackDuration } }
            }
        }
        onClicked: perform()
    }
}
