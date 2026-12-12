pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property var request
    required property string instanceId
    required property string planDigest
    required property bool foreground
    property var numberLocale: Qt.locale()
    readonly property bool fromCelsius: direction.currentIndex === 0
    readonly property bool waiting: request.status === "waiting"

    property bool initialized: false
    Component.onCompleted: initialized = true

    function reset() {
        if (!initialized) return;
        request?.clear();
        valueField.text = "";
        direction.currentIndex = 0;
    }
    onInstanceIdChanged: reset()
    onPlanDigestChanged: reset()
    onForegroundChanged: { if (!foreground) reset(); }

    function convert() {
        if (!submit.enabled) return;
        const amount = Number.fromLocaleString(numberLocale, valueField.text);
        request.convert(instanceId, planDigest, fromCelsius ? "c-to-f" : "f-to-c", Math.round(amount * 1000));
    }

    function formatResult(milli: int): string {
        const digits = milli % 1000 === 0 ? 0 : milli % 100 === 0 ? 1 : milli % 10 === 0 ? 2 : 3;
        const number = (milli / 1000).toLocaleString(numberLocale, "f", digits);
        return fromCelsius ? qsTr("%1 °F").arg(number) : qsTr("%1 °C").arg(number);
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 16
        spacing: 6

        Label {
            Layout.fillWidth: true
            text: qsTr("Temperature converter")
            textFormat: Text.PlainText
            font.family: ShellTheme.fontFamily
            font.pixelSize: 18
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        ShellComboBox {
            id: direction
            objectName: "converterDirection"
            Layout.fillWidth: true
            enabled: root.foreground
            Accessible.name: qsTr("Conversion direction")
            textRole: "label"
            model: [{label: qsTr("Celsius to Fahrenheit")}, {label: qsTr("Fahrenheit to Celsius")}]
            onCurrentIndexChanged: root.request?.clear()
        }
        Label {
            id: inputLabel
            Layout.fillWidth: true
            text: root.fromCelsius ? qsTr("Temperature (°C)") : qsTr("Temperature (°F)")
            textFormat: Text.PlainText
            color: ShellTheme.onSurface
        }
        ShellTextField {
            id: valueField
            objectName: "converterInput"
            Layout.fillWidth: true
            enabled: root.foreground
            focus: true
            Accessible.name: inputLabel.text
            selectByMouse: true
            maximumLength: 24
            inputMethodHints: Qt.ImhFormattedNumbersOnly
            validator: DoubleValidator {
                locale: root.numberLocale.name
                bottom: -100000
                top: 100000
                decimals: 3
                notation: DoubleValidator.StandardNotation
            }
            onTextChanged: root.request?.clear()
            onAccepted: root.convert()
        }
        Label {
            id: result
            objectName: "converterResult"
            Layout.fillWidth: true
            Layout.fillHeight: true
            verticalAlignment: Text.AlignVCenter
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            font.family: ShellTheme.fontFamily
            font.pixelSize: root.request.status === "result" ? 24 : 14
            font.weight: root.request.status === "result" ? Font.DemiBold : Font.Normal
            color: root.request.status === "result" ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
            text: {
                if ((valueField.text.length && !valueField.acceptableInput) || root.request.status === "invalid")
                    return qsTr("Enter a number from %1 to %2 with up to three decimal places.")
                        .arg((-100000).toLocaleString(root.numberLocale, "f", 0))
                        .arg((100000).toLocaleString(root.numberLocale, "f", 0));
                switch (root.request.status) {
                case "result": return root.formatResult(root.request.resultMilli);
                case "waiting": return qsTr("Converting…");
                case "busy": return qsTr("Another conversion is in progress. Try again.");
                case "unavailable": return qsTr("Conversion is unavailable. Try again.");
                case "cancelled": return qsTr("Conversion cancelled.");
                default: return "";
                }
            }
            Accessible.role: Accessible.StaticText
            Accessible.name: root.request.status === "result" ? qsTr("Result: %1").arg(text) : text
        }
        RowLayout {
            Layout.fillWidth: true
            ShellButton {
                id: submit
                objectName: "converterSubmit"
                Layout.fillWidth: true
                enabled: root.foreground && valueField.acceptableInput && !root.waiting
                    && !!root.instanceId && !!root.planDigest
                text: qsTr("Convert")
                onClicked: root.convert()
            }
            ShellButton {
                objectName: "converterClear"
                enabled: root.foreground && (valueField.text.length > 0 || root.request.status !== "idle")
                text: qsTr("Clear")
                onClicked: {
                    root.request.clear();
                    valueField.text = "";
                    valueField.forceActiveFocus(Qt.OtherFocusReason);
                }
            }
        }
    }
}
