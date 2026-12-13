pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ColumnLayout {
    id: root
    required property var provider
    readonly property bool available: provider?.available === true
    readonly property int confirmedPercent: available ? provider.percent : 0
    visible: available
    spacing: 4

    RowLayout {
        Layout.fillWidth: true
        Label {
            id: title
            Layout.fillWidth: true
            text: qsTr("Display brightness")
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
            font.family: ShellTheme.fontFamily
            font.weight: Font.DemiBold
            Accessible.ignored: true
        }
        Label {
            id: level
            objectName: "displayBrightnessPercent"
            text: qsTr("%1%").arg(root.confirmedPercent)
            color: ShellTheme.onSurfaceMuted
            font.family: ShellTheme.fontFamily
            Accessible.ignored: true
        }
    }
    ShellSlider {
        id: slider
        objectName: "displayBrightnessSlider"
        Layout.fillWidth: true
        from: 0
        to: 100
        stepSize: root.available ? root.provider.stepPercent : 1
        live: false
        enabled: root.available && !root.provider.busy
        Accessible.name: title.text
        Accessible.description: level.text

        property double pressedRevision: 0
        onPressedChanged: {
            if (pressed)
                pressedRevision = root.provider.deviceRevision;
        }
        Binding {
            target: slider
            property: "value"
            value: root.confirmedPercent
        }
        // Pointer release, keyboard and accessibility edits all set value.
        // Keep the thumb on the reported level until the driver confirms.
        onValueChanged: {
            if (value === root.confirmedPercent)
                return;
            const target = Math.round(value);
            if (visible && enabled && target !== root.confirmedPercent
                && (!pressed || pressedRevision === root.provider.deviceRevision))
                root.provider.setPercent(target);
            value = root.confirmedPercent;
        }
    }
    Label {
        objectName: "displayBrightnessError"
        Layout.fillWidth: true
        visible: text.length > 0
        text: root.provider?.errorText ?? ""
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        color: ShellTheme.error
        font.family: ShellTheme.fontFamily
        Accessible.role: Accessible.AlertMessage
    }
}
