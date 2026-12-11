pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

RowLayout {
    id: root

    required property string savedOutput
    required property string label
    required property string resetLabel
    property alias pickerName: picker.objectName
    property alias resetName: resetButton.objectName
    property list<string> connectedOutputNames: Array.from(Application.screens, screen => screen.name)
        .filter(name => name.length > 0).sort()
    signal outputRequested(string output)
    signal keyboardFocusRequested(Item control)

    spacing: 12

    ShellComboBox {
        id: picker
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
        Accessible.name: root.label
        // The Basic popup highlights rows with a neutral surface color.
        palette.highlightedText: ShellTheme.onSurface
        model: {
            const choices = [{label: qsTr("All displays"), output: ""}];
            for (const output of root.connectedOutputNames)
                choices.push({label: output, output: output});
            if (root.savedOutput && !root.connectedOutputNames.includes(root.savedOutput))
                choices.push({label: qsTr("%1 (disconnected)").arg(root.savedOutput), output: root.savedOutput});
            return choices;
        }
        textRole: "label"
        valueRole: "output"
        currentValue: root.savedOutput
        onModelChanged: { if (popup?.visible) popup.close(); }
        onVisibleChanged: { if (!visible && popup?.visible) popup.close(); }
        onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(picker); }
        onActivated: index => {
            const output = valueAt(index);
            currentValue = Qt.binding(() => root.savedOutput);
            if (enabled && typeof output === "string" && output !== root.savedOutput)
                root.outputRequested(output);
        }
    }

    ShellButton {
        id: resetButton
        text: qsTr("Reset")
        implicitHeight: Math.max(44, implicitContentHeight + topPadding + bottomPadding)
        enabled: root.savedOutput.length > 0
        Accessible.name: root.resetLabel
        onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(resetButton); }
        onClicked: root.outputRequested("")
    }
}
