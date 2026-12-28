pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: page
    objectName: "calculatorProgrammerPage"
    required property var calculator
    signal useRequested(string value)

    readonly property bool compact: width < 380 || height < 490
    readonly property int gap: compact ? 6 : 10
    readonly property int bits: [8, 16, 32, 64][size.currentIndex] || 32
    readonly property var operations: ["", "AND", "OR", "XOR", "NOT", "SHL", "SHR", "+", "-", "*"]
    readonly property string op: operations[operation.currentIndex] || ""
    readonly property bool shift: op === "SHL" || op === "SHR"
    readonly property bool binaryOp: !!op && op !== "NOT"
    onShiftChanged: second.clear()
    property int base: 10
    property bool signedMode: false
    property string inputError: ""
    property string copiedKey: ""
    readonly property var word: {
        if (inputError || !first.text || (binaryOp && !second.text))
            return null;
        return calculator.programmer.compute(first.text, op, binaryOp ? second.text : "", base, bits, signedMode);
    }
    readonly property string problem: inputError || (word && word.error) || ""
    readonly property bool valid: !!word && !problem
    onWordChanged: copiedKey = ""

    function edit() {
        first.forceActiveFocus(Qt.OtherFocusReason);
        first.selectAll();
    }

    function changeFormat(radix, key, signedValue) {
        // Preserve the bit pattern using strings throughout, including for 64-bit words.
        for (const field of [first, second]) {
            if (!field.text || (field === second && (!binaryOp || shift)))
                continue;
            const parsed = calculator.programmer.compute(field.text, "", "", base, bits, signedMode);
            if (!parsed.error) {
                if (signedValue !== signedMode)
                    field.text = calculator.programmer.compute(parsed.hex, "", "", 16, bits, signedValue).decimal;
                else
                    field.text = parsed[key];
            }
        }
        base = radix;
        signedMode = signedValue;
        edit();
    }

    function selectOperation(index) {
        operation.currentIndex = index;
        if (binaryOp) {
            second.forceActiveFocus(Qt.OtherFocusReason);
            second.selectAll();
        } else {
            second.clear();
            edit();
        }
    }

    function setValue(value) {
        inputError = "";
        first.text = value;
        selectOperation(0);
    }

    function commit() {
        if (valid)
            setValue(word.value);
    }

    function copy(key) {
        if (valid && calculator.copyWord(word[key])) {
            copiedKey = key;
            copied.restart();
        }
    }

    function key(field, event) {
        if (event.matches(StandardKey.Paste)) {
            const value = calculator.pasteText();
            const start = field.selectionStart;
            const end = field.selectionEnd;
            if (!value || /[\r\n\u2028\u2029]/.test(value) || field.length - (end - start) + value.length > 66) {
                inputError = qsTr("Paste one integer up to 66 characters long.");
            } else {
                field.remove(start, end);
                field.insert(start, value);
                field.cursorPosition = start + value.length;
            }
        } else if (event.matches(StandardKey.Copy) && !field.selectedText) {
            copy("value");
        } else if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier)) {
            return false;
        } else if (event.text === "=") {
            commit();
        } else {
            const index = ["", "&", "|", "^", "~", "<", ">", "+", "-", "*"].indexOf(event.text);
            const typingSign = field.selectionStart === 0 && (!field.selectedText || field.text === "0");
            if (index <= 0 || ((event.text === "-" || event.text === "+") && typingSign))
                return false;
            if (field === second && valid)
                commit();
            selectOperation(index);
        }
        return true;
    }

    Keys.onEscapePressed: setValue("0")
    Timer {
        id: copied
        interval: 1300
        onTriggered: page.copiedKey = ""
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: page.gap
        RowLayout {
            Layout.fillWidth: true
            spacing: page.gap
            ShellComboBox {
                id: size
                objectName: "wordSize"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: [qsTr("8 bits"), qsTr("16 bits"), qsTr("32 bits"), qsTr("64 bits")]
                currentIndex: 2
                Accessible.name: qsTr("Word size")
            }
            ShellComboBox {
                objectName: "wordSign"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: [qsTr("Unsigned"), qsTr("Signed")]
                Accessible.name: qsTr("Decimal representation")
                onActivated: index => {
                    if (page.base === 10 && page.signedMode !== (index === 1))
                        page.changeFormat(10, "decimal", index === 1);
                    else
                        page.signedMode = index === 1;
                }
            }
            ShellButton {
                objectName: "wordClear"
                Layout.preferredWidth: 56
                text: qsTr("AC")
                Accessible.name: qsTr("Clear all")
                onClicked: page.setValue("0")
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: page.gap
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            Operand {
                id: first
                objectName: "wordLeft"
                focus: true
                text: "0"
                placeholderText: qsTr("Value")
                Accessible.name: qsTr("First number in base %1").arg(page.base)
            }
            ShellComboBox {
                id: operation
                objectName: "wordOperation"
                Layout.preferredWidth: page.compact ? 94 : 110
                model: [qsTr("Value"), "AND", "OR", "XOR", "NOT", "SHL", "SHR", "+", "−", "×"]
                Accessible.name: qsTr("Operation")
                onActivated: index => page.selectOperation(index)
            }
            Operand {
                id: second
                objectName: "wordRight"
                visible: page.binaryOp
                placeholderText: page.shift ? qsTr("Count") : qsTr("Value")
                Accessible.name: page.shift ? qsTr("Decimal shift count") : qsTr("Second number in base %1").arg(page.base)
            }
        }

        Label {
            objectName: "wordStatus"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 34
            verticalAlignment: Text.AlignVCenter
            color: page.problem ? ShellTheme.error : ShellTheme.onSurfaceMuted
            font.pixelSize: 13
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            text: page.problem || (page.shift ? qsTr("Shift count in decimal, from 0 to %1.").arg(page.bits - 1)
                : qsTr("Select a base below. Arithmetic wraps at %1 bits.").arg(page.bits))
            Accessible.role: page.problem ? Accessible.AlertMessage : Accessible.StaticText
        }

        Pane {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            Layout.minimumWidth: 0
            padding: page.compact ? 6 : 10
            background: ShellSectionBackground {}
            contentItem: ColumnLayout {
                spacing: page.gap
                Repeater {
                    model: [
                        {label: "HEX", key: "hex", radix: 16, name: qsTr("Hexadecimal")},
                        {label: "DEC", key: "decimal", radix: 10, name: qsTr("Decimal")},
                        {label: "OCT", key: "octal", radix: 8, name: qsTr("Octal")},
                        {label: "BIN", key: "binary", radix: 2, name: qsTr("Binary")}
                    ]
                    delegate: RowLayout {
                        id: representation
                        required property var modelData
                        readonly property bool binary: modelData.radix === 2
                        readonly property string value: page.valid ? page.word[modelData.key] : ""
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.preferredHeight: binary && page.bits === 64 ? 100 : 54
                        spacing: page.gap
                        ShellButton {
                            objectName: "wordBase_" + representation.modelData.key
                            Layout.preferredWidth: 56
                            text: representation.modelData.label
                            horizontalPadding: 2
                            checked: page.base === representation.modelData.radix
                            Accessible.name: representation.modelData.name
                            onClicked: page.changeFormat(representation.modelData.radix, representation.modelData.key, page.signedMode)
                        }
                        Label {
                            objectName: "wordResult_" + representation.modelData.key
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.fillHeight: true
                            Layout.minimumHeight: 0
                            LayoutMirroring.enabled: false
                            horizontalAlignment: Text.AlignRight
                            verticalAlignment: Text.AlignVCenter
                            textFormat: Text.PlainText
                            text: !representation.value ? "—" : representation.binary
                                ? representation.value.match(/.{1,4}/g).join(" ") : representation.value
                            color: page.base === representation.modelData.radix ? ShellTheme.appAccent("Calculator") : ShellTheme.onSurface
                            font.family: "monospace"
                            font.pixelSize: representation.binary ? 15 : page.compact ? 18 : 21
                            fontSizeMode: Text.Fit
                            minimumPixelSize: 10
                            wrapMode: representation.binary ? Text.WordWrap : Text.NoWrap
                            Accessible.name: representation.modelData.name + " " + text
                        }
                        ShellButton {
                            objectName: "wordCopy_" + representation.modelData.key
                            Layout.preferredWidth: 60
                            flat: true
                            horizontalPadding: 2
                            enabled: page.valid
                            text: page.copiedKey === representation.modelData.key ? qsTr("Copied") : qsTr("Copy")
                            Accessible.name: qsTr("Copy %1").arg(representation.modelData.name)
                            onClicked: page.copy(representation.modelData.key)
                        }
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: page.gap
            ShellButton {
                objectName: "wordBits"
                Layout.preferredWidth: page.compact ? 88 : 108
                horizontalPadding: 4
                text: qsTr("Edit bits")
                enabled: page.valid
                onClicked: editor.open()
            }
            ShellButton {
                objectName: "wordEquals"
                Layout.preferredWidth: 56
                text: "="
                enabled: page.valid && !!page.op
                Accessible.name: qsTr("Apply operation")
                onClicked: page.commit()
            }
            ShellButton {
                objectName: "wordUse"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                horizontalPadding: 4
                text: qsTr("Use in calculator")
                Accessible.description: qsTr("Use the decimal result")
                highlighted: enabled
                enabled: page.valid
                onClicked: page.useRequested(page.word.decimal)
            }
        }
    }

    component Operand: ShellTextField {
        id: input
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        Layout.preferredHeight: page.compact ? 42 : 50
        horizontalAlignment: TextInput.AlignRight
        selectByMouse: true
        font.pixelSize: page.compact ? 16 : 19
        font.features: ({tnum: 1})
        validator: RegularExpressionValidator { regularExpression: /[^\r\n\p{Zl}\p{Zp}]{0,66}/ }
        Keys.onPressed: event => event.accepted = page.key(input, event)
        onTextChanged: page.inputError = ""
        onAccepted: page.commit()
    }

    ShellAppDialog {
        id: editor
        objectName: "wordEditor"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(page.width, 420)
        modal: true
        title: qsTr("Edit bits · %1 to 0").arg(page.bits - 1)
        standardButtons: Dialog.Close
        onClosed: page.edit()
        contentItem: GridLayout {
            columns: 8
            rowSpacing: 4
            columnSpacing: 4
            LayoutMirroring.enabled: false
            LayoutMirroring.childrenInherit: true
            Repeater {
                model: editor.visible ? page.bits : 0
                delegate: ShellButton {
                    required property int index
                    readonly property int bit: page.bits - 1 - index
                    objectName: "wordBit_" + bit
                    Layout.fillWidth: true
                    Layout.preferredWidth: 32
                    Layout.minimumWidth: 0
                    Layout.preferredHeight: page.compact ? 32 : 37
                    horizontalPadding: 2
                    text: page.valid ? page.word.binary[index] : ""
                    checked: text === "1"
                    Accessible.name: qsTr("Bit %1, %2").arg(bit).arg(text)
                    ToolTip.text: qsTr("Bit %1").arg(bit)
                    ToolTip.visible: hovered || visualFocus
                    onClicked: {
                        const next = page.calculator.programmer.compute(page.word.value, "TOGGLE",
                            String(bit), page.base, page.bits, page.signedMode);
                        if (!next.error) {
                            first.text = next.value;
                            operation.currentIndex = 0;
                            second.clear();
                        }
                    }
                }
            }
        }
    }
}
