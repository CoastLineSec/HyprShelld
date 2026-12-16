pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls.Basic as Basic
import QtQuick.Layouts

// Short, mutually exclusive options. The owner confirms a selection through
// currentIndex so a failed write never leaves the optimistic option selected.
Basic.Control {
    id: choice

    required property list<string> model
    required property int currentIndex
    signal activated(int index)
    readonly property bool useMenu: ControlMetrics.structured
        || width < model.length * (labelMetrics.advanceWidth + (ControlMetrics.precise ? 32 : 14))
    implicitWidth: 165
    implicitHeight: 44
    focusPolicy: Qt.StrongFocus
    Accessible.role: Accessible.Grouping
    Accessible.description: model[currentIndex] ?? ""

    TextMetrics {
        id: labelMetrics
        font: choice.font
        text: choice.model.reduce((a, b) => a.length > b.length ? a : b, "")
    }

    function select(index: int) {
        if (enabled && currentIndex !== index && index >= 0 && index < model.length)
            activated(index);
    }
    Keys.onDownPressed: select(currentIndex + 1)
    Keys.onUpPressed: select(currentIndex - 1)
    Keys.onRightPressed: select(currentIndex + (mirrored ? -1 : 1))
    Keys.onLeftPressed: select(currentIndex + (mirrored ? 1 : -1))
    Keys.onPressed: event => {
        if (useMenu && [Qt.Key_Space, Qt.Key_Return, Qt.Key_Enter].includes(event.key)) {
            menu.forceActiveFocus(Qt.TabFocusReason);
            menu.popup.open();
            event.accepted = true;
        } else if (event.key === Qt.Key_Home || event.key === Qt.Key_End) {
            select(event.key === Qt.Key_Home ? 0 : model.length - 1);
            event.accepted = true;
        }
    }

    background: Rectangle {
        visible: !choice.useMenu
        radius: ControlMetrics.radius(height)
        color: ControlMetrics.precise ? "transparent" : ShellTheme.well
        border.width: choice.visualFocus ? SettingsMetrics.focusWidth : 0
        border.color: SettingsMetrics.focusColor
    }
    contentItem: Item {
        ShellComboBox {
            id: menu
            anchors.fill: parent
            visible: choice.useMenu
            focusPolicy: Qt.ClickFocus
            onVisibleChanged: {
                if (!visible && popup.visible)
                    popup.close();
            }
            Rectangle {
                anchors.fill: parent
                radius: ControlMetrics.radius(height)
                color: "transparent"
                border.width: choice.visualFocus ? SettingsMetrics.focusWidth : 0
                border.color: SettingsMetrics.focusColor
            }
            Accessible.name: choice.Accessible.name
            model: choice.model
            currentIndex: choice.currentIndex
            onActivated: index => {
                choice.select(index);
                currentIndex = Qt.binding(() => choice.currentIndex);
            }
        }
        RowLayout {
            anchors.fill: parent
            anchors.margins: 3
            visible: !choice.useMenu
            spacing: 2
            Repeater {
                model: choice.model
                delegate: Basic.AbstractButton {
                    id: segment
                    required property string modelData
                    required property int index
                    objectName: choice.objectName + "Option" + index
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.preferredWidth: 1
                    checked: choice.currentIndex === index
                    text: modelData
                    focusPolicy: Qt.NoFocus
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: checked
                    Accessible.name: text
                    Accessible.checkable: true
                    onClicked: {
                        choice.forceActiveFocus(Qt.MouseFocusReason);
                        choice.select(index);
                    }
                    background: ControlSurface {
                        implicitHeight: 0
                        flat: !segment.checked
                        visible: !ControlMetrics.precise
                        hovered: segment.hovered
                        pressed: segment.down
                        emphasized: SettingsMetrics.active && SettingsMetrics.highContrast && segment.checked
                        restingColor: ShellTheme.neutralButtonHover
                    }
                    contentItem: RowLayout {
                        spacing: 4
                        ChoiceIndicator {
                            visible: ControlMetrics.precise
                            radio: true
                            control: segment
                        }
                        Text {
                            Layout.fillWidth: true
                            horizontalAlignment: ControlMetrics.precise ? Text.AlignLeft : Text.AlignHCenter
                            text: segment.text
                            font: choice.font
                            color: !segment.enabled ? ShellTheme.onSurfaceDisabled
                                : SettingsMetrics.active && SettingsMetrics.highContrast
                                ? (segment.checked && !ControlMetrics.precise ? ShellTheme.primaryForeground : ShellTheme.onSurface)
                                : segment.checked ? ShellTheme.onSurface : ShellTheme.onSurfaceMuted
                            elide: Text.ElideRight
                            Accessible.ignored: true
                        }
                    }
                }
            }
        }
    }
}
