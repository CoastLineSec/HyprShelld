pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ColumnLayout {
    id: root

    required property string title
    required property string pickerName
    required property string resetName
    required property string resetLabel
    required property string savedValue
    required property string defaultValue
    required property bool writable
    property var choices: ["top", "bottom", "left", "right"]
    property var labels: ({"top": qsTr("Top"), "bottom": qsTr("Bottom"),
        "left": qsTr("Left"), "right": qsTr("Right")})
    property var conflicts: ({})
    readonly property alias pickerControl: picker
    property string errorText: ""
    property string description: ""
    signal valueRequested(string value)
    signal keyboardFocusRequested(Item control)

    function request(value: string) {
        if (writable && choices.includes(value) && value !== savedValue && !conflicts[value])
            valueRequested(value);
    }

    Label {
        Layout.fillWidth: true
        text: root.title
        color: ShellTheme.onSurface
        Accessible.role: Accessible.Heading
    }
    RowLayout {
        Layout.fillWidth: true
        spacing: 12
        ShellComboBox {
            id: picker
            objectName: root.pickerName
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
            Accessible.name: root.title
            enabled: root.writable
            palette.highlightedText: ShellTheme.onSurface
            model: root.choices.map(value => root.labels[value])
            currentIndex: root.choices.indexOf(root.savedValue)
            delegate: ShellItemDelegate {
                id: option
                required property int index
                required property string modelData
                readonly property string reason: root.conflicts[root.choices[index]] || ""
                width: ListView.view.width
                selectedOption: index === picker.currentIndex
                text: reason ? qsTr("%1 — %2").arg(modelData).arg(reason) : modelData
                enabled: !reason
                highlighted: picker.highlightedIndex === index
                contentItem: Label {
                    text: option.text
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    verticalAlignment: Text.AlignVCenter
                    color: option.enabled ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                }
                Accessible.description: reason
            }
            onActivated: index => {
                currentIndex = Qt.binding(() => root.choices.indexOf(root.savedValue));
                root.request(root.choices[index] || "");
            }
            function step(direction: int) {
                for (let i = currentIndex + direction; i >= 0 && i < count; i += direction) {
                    if (!root.conflicts[root.choices[i]]) {
                        root.request(root.choices[i]);
                        return;
                    }
                }
            }
            Keys.onDownPressed: event => { event.accepted = !popup.visible; if (event.accepted) step(1); }
            Keys.onUpPressed: event => { event.accepted = !popup.visible; if (event.accepted) step(-1); }
            onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(picker); }
            onVisibleChanged: { if (!visible && popup?.visible) popup.close(); }
        }
        ShellButton {
            id: reset
            objectName: root.resetName
            text: qsTr("Reset")
            Accessible.name: root.resetLabel
            implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
            enabled: root.writable && root.defaultValue !== root.savedValue && !root.conflicts[root.defaultValue]
            onClicked: root.request(root.defaultValue)
            onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(reset); }
        }
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.description
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }
    Label {
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.errorText
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.error
        Accessible.role: Accessible.AlertMessage
    }
}
