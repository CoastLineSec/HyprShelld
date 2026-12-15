pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

AbstractButton {
    id: header
    required property SystemMonitorButton trigger
    required property string section
    property string detail: ""
    property string value: ""
    property string detailName: ""
    property string valueName: ""
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    implicitHeight: Math.max(32, contentItem.implicitHeight + 4)
    horizontalPadding: 5
    hoverEnabled: true
    checked: visible && !!trigger?.sectionExpanded(section)
    Accessible.name: text
    Accessible.description: [detail, value, checked ? qsTr("Collapse") : qsTr("Expand")].filter(Boolean).join(" · ")
    Accessible.checkable: true
    Accessible.checked: checked
    onClicked: trigger.toggleSection(section)

    background: ControlSurface {
        flat: true
        hovered: header.hovered
        pressed: header.down
        focused: header.visualFocus
    }

    component Heading: Label {
        textFormat: Text.PlainText
        color: ShellTheme.onSurface
        font.family: ShellTheme.fontFamily
        font.pixelSize: 15
        font.weight: Font.DemiBold
        Accessible.ignored: true
    }

    contentItem: RowLayout {
        spacing: 7
        Heading {
            text: header.checked ? "▾" : "▸"
            horizontalAlignment: Text.AlignHCenter
            Layout.preferredWidth: 12
            color: header.hovered || header.visualFocus ? ShellTheme.primary : ShellTheme.onSurfaceMuted
        }
        Heading { text: header.text }
        Heading {
            objectName: header.detailName
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: header.detail
            font.pixelSize: 12
            font.weight: Font.Normal
            color: ShellTheme.onSurfaceMuted
            horizontalAlignment: header.value ? Text.AlignLeft : Text.AlignRight
            wrapMode: Text.Wrap
        }
        Heading {
            objectName: header.valueName
            visible: text.length > 0
            text: header.value
            font.pixelSize: 17
            font.features: ({"tnum": 1})
        }
    }
}
