pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: page
    objectName: "calculatorPage"

    required property var calculator
    property string inputError: ""
    readonly property string problem: inputError || calculator.error
    readonly property bool canCopy: !problem && !!calculator.result
    readonly property bool continuing: calculator.evaluated && !entry.selectedText
        && entry.cursorPosition === entry.length
    readonly property int gap: Math.min(ControlMetrics.panelGap, height < 490 ? 6 : 9)
    readonly property bool compact: width < 380 || height < 490
    focus: true

    function edit() {
        entry.forceActiveFocus(Qt.OtherFocusReason);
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
        if (continuing) {
            const next = /^[+\-−×*÷/^%]/.test(value);
            let result = calculator.result;
            if (value === "^" && result.startsWith("-"))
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
        const text = prefix.replace(/%+$/, "");
        if (text.endsWith(")")) {
            let depth = 1;
            for (let i = text.length - 2; i >= 0; --i) {
                if (text[i] === ")")
                    ++depth;
                else if (text[i] === "(" && --depth === 0)
                    return text.slice(0, i).replace(/[a-z]+$/i, "").length;
            }
        }
        return text.replace(/[\d.,]+(?:[Ee][+\-−]?\d+)?$/, "").length;
    }

    function applyUnary(operation) {
        const end = entry.selectionEnd;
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
        const prefix = operation === "sqrt" ? "sqrt(" : operation === "inverse" ? "1/("
            : operation === "sign" ? "-(" : "(";
        const value = prefix + operand + (operation === "square" ? ")^2" : ")");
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
        else if (event.text && (continuing || !entry.activeFocus) && /^[0-9+\-−×÷^%()a-z]$/i.test(event.text))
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
        anchors.fill: parent
        spacing: page.gap

        ShellTextField {
            id: entry
            objectName: "calculatorExpression"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.preferredHeight: page.compact ? 40 : 46
            LayoutMirroring.enabled: false
            horizontalAlignment: TextInput.AlignRight
            leftPadding: 12
            rightPadding: 12
            font.pixelSize: page.compact ? 17 : 20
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
            Layout.preferredHeight: page.compact ? 60 : 78
            Layout.minimumHeight: 52
            ShellButton {
                objectName: "calculatorCopy"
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
                    : (page.calculator.approximate ? "≈ " : "") + page.calculator.result)
                textFormat: Text.PlainText
                font.pixelSize: page.problem ? 14 : longNumber ? (page.compact ? 16 : 20) : page.compact ? 36 : 46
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
                    palette.buttonText: recall && enabled ? ShellTheme.accentText : ShellTheme.onSurface
                    Accessible.name: modelData.description
                    Accessible.description: recall ? page.calculator.memory : ""
                    ToolTip.text: modelData.description + (recall && enabled ? " · " + page.calculator.memory : "")
                    ToolTip.visible: hovered || visualFocus
                    ToolTip.delay: 450
                    onClicked: {
                        if (page.calculator.memoryCommand(modelData.action) && recall)
                            page.edit();
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 32
            Layout.preferredHeight: 40
            spacing: page.gap
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            PadKey { name: "Clear"; text: qsTr("AC"); description: qsTr("Clear all"); perform: () => page.clear() }
            PadKey { name: "Left"; text: "("; description: qsTr("Open parenthesis") }
            PadKey { name: "Right"; text: ")"; description: qsTr("Close parenthesis") }
            PadKey { name: "Percent"; text: "%"; description: qsTr("Percent") }
            PadKey { name: "Power"; text: "xʸ"; description: qsTr("Raise to power"); value: "^" }
            PadKey {
                name: "Erase"
                text: "⌫"
                description: qsTr("Backspace")
                autoRepeat: true
                perform: () => page.erase()
            }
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

            PadKey { name: "Inverse"; text: "1/x"; description: qsTr("Reciprocal"); perform: () => page.applyUnary("inverse") }
            PadKey { name: "Square"; text: "x²"; description: qsTr("Square"); perform: () => page.applyUnary("square") }
            PadKey { name: "Root"; text: "√x"; description: qsTr("Square root"); perform: () => page.applyUnary("sqrt") }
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
        font.pixelSize: digit || operatorKey || highlighted ? (page.compact ? 23 : 26) : (page.compact ? 16 : 18)
        font.weight: Font.Medium
        palette.buttonText: operatorKey ? ShellTheme.accentText : digit ? ShellTheme.onBackground : ShellTheme.onSurface
        background: ControlSurface {
            restingColor: button.operatorKey ? ShellTheme.overlay(ShellTheme.primary, 0.13, ShellTheme.card)
                : button.digit ? ShellTheme.floating : ShellTheme.neutralButton
            emphasized: button.highlighted
            pressed: button.down
            hovered: button.hovered
            focused: button.visualFocus
        }
        onClicked: perform()
    }
}
