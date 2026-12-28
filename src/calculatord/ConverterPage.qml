pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: page
    objectName: "calculatorConverterPage"
    required property var calculator
    signal useRequested(string value)

    readonly property bool compact: width < 380 || height < 490
    readonly property int gap: compact ? 6 : 10
    readonly property var choices: category.currentIndex < 0 ? [] : calculator.units.units(category.currentIndex)
    property string inputError: ""
    readonly property var conversion: {
        if (inputError || !amount.text.trim() || source.currentIndex < 0 || target.currentIndex < 0)
            return null;
        return calculator.units.convert(category.currentIndex, source.currentIndex, target.currentIndex,
            amount.text, calculator.precision);
    }
    readonly property string problem: inputError || (conversion && conversion.error) || ""
    readonly property string result: (!problem && conversion && conversion.value) || ""
    onResultChanged: copied.stop()

    function edit() {
        amount.forceActiveFocus(Qt.OtherFocusReason);
        amount.selectAll();
    }

    function swap() {
        const previous = source.currentIndex;
        source.currentIndex = target.currentIndex;
        target.currentIndex = previous;
        edit();
    }

    function copy() {
        if (result && calculator.copyNumber(result))
            copied.restart();
    }

    function paste() {
        const value = calculator.pasteText();
        const start = amount.selectionStart;
        const end = amount.selectionEnd;
        if (!value || /[\r\n\u2028\u2029]/.test(value) || amount.length - (end - start) + value.length > 256) {
            inputError = qsTr("Paste a single number up to 256 characters long.");
            return;
        }
        amount.remove(start, end);
        amount.insert(start, value);
        amount.cursorPosition = start + value.length;
    }

    Keys.onPressed: event => {
        if (event.matches(StandardKey.Copy))
            page.copy();
        else if (event.matches(StandardKey.Save))
            page.swap();
        else if (event.key === Qt.Key_Escape) {
            page.inputError = "";
            amount.clear();
            page.edit();
        } else {
            return;
        }
        event.accepted = true;
    }

    Timer {
        id: copied
        interval: 1300
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: page.gap
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Label {
                text: qsTr("Convert")
                color: ShellTheme.onBackground
                font.pixelSize: 18
                font.weight: Font.DemiBold
            }
            ShellComboBox {
                id: category
                objectName: "converterCategory"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                model: page.calculator.units.categories
                Accessible.name: qsTr("Measurement category")
                onActivated: {
                    source.currentIndex = 0;
                    target.currentIndex = 1;
                    page.edit();
                }
            }
        }

        UnitPanel {
            ColumnLayout {
                anchors.fill: parent
                spacing: page.gap
                RowLayout {
                    Heading { text: qsTr("From") }
                    ShellButton {
                        objectName: "converterImport"
                        text: qsTr("Use calculator result")
                        flat: true
                        enabled: !!page.calculator.result
                        Accessible.description: page.calculator.result
                        onClicked: {
                            page.inputError = "";
                            amount.text = page.calculator.result;
                            page.edit();
                        }
                    }
                }
                ShellComboBox {
                    id: source
                    objectName: "converterFrom"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: page.choices
                    Accessible.name: qsTr("From unit")
                }
                ShellTextField {
                    id: amount
                    objectName: "converterInput"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.fillHeight: true
                    Layout.minimumHeight: 40
                    LayoutMirroring.enabled: false
                    horizontalAlignment: TextInput.AlignRight
                    leftPadding: 12
                    rightPadding: 12
                    focus: true
                    selectByMouse: true
                    font.pixelSize: page.compact ? 22 : 28
                    font.features: ({tnum: 1})
                    placeholderText: qsTr("Enter a number")
                    Accessible.name: qsTr("Amount in %1").arg(source.currentText)
                    text: "1"
                    validator: RegularExpressionValidator { regularExpression: /[^\r\n\p{Zl}\p{Zp}]{0,256}/ }
                    onTextChanged: page.inputError = ""
                    onAccepted: {
                        if (page.result)
                            page.useRequested(page.result);
                    }
                    Keys.onPressed: event => {
                        if (event.matches(StandardKey.Paste))
                            page.paste();
                        else if (event.matches(StandardKey.Copy) && !selectedText)
                            page.copy();
                        else
                            return;
                        event.accepted = true;
                    }
                    ContextMenu.menu: Menu {
                        MenuItem { text: qsTr("Cut"); enabled: !!amount.selectedText; onTriggered: amount.cut() }
                        MenuItem { text: qsTr("Copy"); enabled: !!amount.selectedText; onTriggered: amount.copy() }
                        MenuItem { text: qsTr("Paste"); onTriggered: page.paste() }
                        MenuItem { text: qsTr("Select all"); onTriggered: amount.selectAll() }
                    }
                }
            }
        }

        ShellButton {
            objectName: "converterSwap"
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("⇅  Swap units")
            Accessible.name: qsTr("Swap units")
            ToolTip.text: qsTr("Swap units (Ctrl+S)")
            ToolTip.visible: hovered || visualFocus
            ToolTip.delay: 500
            onClicked: page.swap()
        }

        UnitPanel {
            ColumnLayout {
                anchors.fill: parent
                spacing: page.gap
                RowLayout {
                    Heading { text: qsTr("To") }
                    ShellButton {
                        objectName: "converterCopy"
                        text: copied.running ? qsTr("Copied") : qsTr("Copy")
                        Accessible.name: qsTr("Copy converted number")
                        enabled: !!page.result
                        flat: true
                        onClicked: page.copy()
                    }
                }
                ShellComboBox {
                    id: target
                    objectName: "converterTo"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    model: page.choices
                    Component.onCompleted: currentIndex = 1
                    Accessible.name: qsTr("To unit")
                }
                Label {
                    objectName: "converterResult"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.fillHeight: true
                    Layout.minimumHeight: 40
                    Layout.rightMargin: 8
                    LayoutMirroring.enabled: false
                    horizontalAlignment: Text.AlignRight
                    verticalAlignment: Text.AlignVCenter
                    textFormat: Text.PlainText
                    text: page.problem || (page.result ? (page.conversion.approximate ? "≈ " : "") + page.result : "—")
                    color: page.problem ? ShellTheme.error : ShellTheme.appAccent("Calculator")
                    font.pixelSize: page.problem ? 15 : text.length > 24 ? 19 : page.compact ? 32 : 40
                    font.weight: Font.Medium
                    font.features: ({tnum: 1})
                    fontSizeMode: Text.Fit
                    minimumPixelSize: 11
                    wrapMode: page.problem ? Text.Wrap : text.length > 24 ? Text.WrapAnywhere : Text.NoWrap
                    Accessible.role: page.problem ? Accessible.AlertMessage : Accessible.StaticText
                    Accessible.name: page.problem || qsTr("%1 %2").arg(text).arg(target.currentText)
                }
            }
        }
        ShellButton {
            objectName: "converterUse"
            Layout.fillWidth: true
            Layout.preferredHeight: page.compact ? 38 : 44
            text: qsTr("Use in calculator")
            highlighted: enabled
            enabled: !!page.result
            onClicked: page.useRequested(page.result)
        }
    }

    component UnitPanel: Pane {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.minimumWidth: 0
        Layout.minimumHeight: 0
        Layout.preferredHeight: 154
        padding: page.compact ? 8 : 13
        background: ShellSectionBackground {}
    }

    component Heading: Label {
        Layout.fillWidth: true
        color: ShellTheme.onSurface
        font.pixelSize: 16
        font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
}
