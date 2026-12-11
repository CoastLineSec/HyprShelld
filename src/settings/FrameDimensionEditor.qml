pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property string title
    required property string resetLabel
    required property string unavailableText
    required property bool editable
    required property int savedValue
    required property int defaultValue
    property string errorText: ""
    property var formatValue: value => qsTr("%1 px").arg(value)
    property alias minimumValue: slider.from
    property alias maximumValue: slider.to
    property alias sliderName: slider.objectName
    property alias readoutName: readout.objectName
    property alias resetName: resetButton.objectName
    readonly property bool previewing: slider.pressed && slider.enabled
    readonly property int previewValue: previewing ? Math.round(slider.value) : savedValue

    signal valueRequested(int value)
    signal resetRequested()
    signal keyboardFocusRequested(Item control)

    spacing: 4
    RowLayout {
        Layout.fillWidth: true
        Label {
            Layout.fillWidth: true
            text: root.title
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
        }
        Label {
            id: readout
            text: root.formatValue(Math.round(slider.value))
            color: ShellTheme.onSurfaceMuted
        }
    }

    RowLayout {
        Layout.fillWidth: true
        ShellSlider {
            id: slider

            Layout.fillWidth: true
            implicitHeight: 44
            value: root.savedValue
            stepSize: 1
            snapMode: Slider.SnapAlways
            enabled: root.editable
            onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(slider); }
            Accessible.name: root.title
            Accessible.description: readout.text

            function commit(next: int) {
                if (enabled && next !== root.savedValue)
                    root.valueRequested(next);
                value = Qt.binding(() => root.savedValue);
            }
            onMoved: { if (!pressed) commit(Math.round(value)); }
            onPressedChanged: { if (!pressed) commit(Math.round(value)); }
            Keys.onPressed: event => {
                if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
                    commit(event.key === Qt.Key_Home ? from : to);
                    event.accepted = true;
                }
            }
        }
        ShellButton {
            id: resetButton
            text: qsTr("Reset")
            implicitHeight: 44
            enabled: root.editable && root.savedValue !== root.defaultValue
            onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(resetButton); }
            Accessible.name: root.resetLabel
            onClicked: root.resetRequested()
        }
    }

    Label {
        Layout.fillWidth: true
        visible: root.unavailableText.length > 0
        text: root.unavailableText
        color: ShellTheme.warning
        wrapMode: Text.Wrap
    }
    Label {
        Layout.fillWidth: true
        visible: root.errorText.length > 0
        text: root.errorText
        textFormat: Text.PlainText
        color: ShellTheme.error
        wrapMode: Text.Wrap
        Accessible.role: Accessible.AlertMessage
    }
}
