pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import QtQuick.Layouts

SettingsRow {
    id: root

    property real from: 0
    property real to: 1
    property real value: 0
    property real stepSize: 0.1
    property int decimals: 1
    property string valueSuffix: ""
    property real controlWidth: 190
    property string valueObjectName: ""

    signal valueModified(real value)

    function formattedValue() {
        const numericValue = Number(root.value);
        if (!Number.isFinite(numericValue))
            return "";
        const snapped = Math.round(numericValue / root.stepSize)
            * root.stepSize;
        const text = Math.abs(numericValue - snapped) > 0.000000001
            ? String(numericValue)
            : numericValue.toFixed(root.decimals);
        return text + root.valueSuffix;
    }

    ColumnLayout {
        Layout.preferredWidth: root.controlWidth
        Layout.maximumWidth: root.controlWidth
        spacing: 0

        Label {
            objectName: root.valueObjectName
            Layout.alignment: Qt.AlignRight
            text: root.formattedValue()
            color: root.palette.text
            font.pixelSize: 12
            textFormat: Text.PlainText
            Accessible.ignored: true
        }

        ShellSlider {
            objectName: root.controlObjectName
            Layout.fillWidth: true
            implicitHeight: Math.max(
                root.minimumTargetSize,
                implicitBackgroundHeight,
                implicitContentHeight + topPadding + bottomPadding
            )
            from: root.from
            to: root.to
            value: root.value
            stepSize: root.stepSize
            snapMode: Slider.SnapAlways
            enabled: root.enabled
            Accessible.name: root.accessibleName
        Accessible.description: root.description

            onMoved: root.valueModified(value)
        }
    }
}
