pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

EmailButton {
    id: root

    required property var editor
    required property var formatter
    signal changed()
    signal problem(string message)
    readonly property bool busy: menu.visible
    readonly property bool hasSelection: editor.selectionEnd > editor.selectionStart
    readonly property int mask: {
        if (!formatter || !formatter.formatting)
            return 0;
        return formatter.styles(editor.selectionStart, editor.selectionEnd);
    }

    objectName: "emailDraftFormat"
    text: "Aa"
    implicitWidth: 46
    visible: !!formatter
    highlighted: !!formatter?.formatting
    Accessible.name: qsTr("Format message")
    Accessible.description: qsTr("Select message text to apply bold, italic or underline.")
    onClicked: menu.open()

    function apply(bit) {
        if (!enabled || !formatter)
            return;
        const before = formatter.formatting;
        if (bit === 0 && !hasSelection)
            formatter.clear();
        else if (!formatter.toggle(editor.selectionStart, editor.selectionEnd, bit))
            problem(qsTr("Select less text or clear some formatting first."));
        if (formatter.formatting !== before)
            changed();
        editor.forceActiveFocus(Qt.ShortcutFocusReason);
    }

    component Option: MenuItem {
        id: option
        required property int bit
        required property string keys
        readonly property bool applied: bit !== 0 && !!(root.mask & bit)
        enabled: root.hasSelection || (!bit && !!root.formatter?.formatting)
        implicitHeight: 40
        horizontalPadding: 12
        Accessible.name: text
        Accessible.description: applied ? qsTr("Applied · %1").arg(keys) : keys
        onTriggered: root.apply(bit)
        contentItem: RowLayout {
            spacing: 14
            Label {
                Layout.fillWidth: true
                text: option.text
                color: option.applied ? ShellTheme.accentText : ShellTheme.onSurface
                opacity: option.enabled ? 1 : 0.5
                font.bold: option.bit === 1
                font.italic: option.bit === 2
                font.underline: option.bit === 4
            }
            Label {
                text: option.keys
                font.pixelSize: 12
                color: ShellTheme.onSurfaceMuted
            }
        }
        background: EmailHighlight {
            selected: option.highlighted || option.applied
            hovered: option.hovered
            pressed: option.down
            focused: option.visualFocus
        }
        Shortcut {
            sequence: option.keys
            enabled: root.enabled && root.visible && root.editor.activeFocus && !root.busy && option.enabled
            onActivated: root.apply(option.bit)
        }
    }
    Menu {
        id: menu
        objectName: "emailFormattingMenu"
        popupType: Popup.Item
        y: root.height + 4
        x: root.width - width
        width: 284
        padding: 6
        modal: true
        background: ShellSectionBackground {}
        MenuItem {
            enabled: false
            visible: !root.hasSelection
            height: visible ? 42 : 0
            contentItem: Label {
                text: qsTr("Select text to format it")
                color: ShellTheme.onSurfaceMuted
                verticalAlignment: Text.AlignVCenter
                leftPadding: 6
            }
        }
        Option { objectName: "emailStyleBold"; bit: 1; keys: "Ctrl+B"; text: qsTr("Bold") }
        Option { objectName: "emailStyleItalic"; bit: 2; keys: "Ctrl+I"; text: qsTr("Italic") }
        Option { objectName: "emailStyleUnderline"; bit: 4; keys: "Ctrl+U"; text: qsTr("Underline") }
        Option {
            objectName: "emailStyleClear"
            bit: 0
            keys: "Ctrl+\\"
            text: root.hasSelection ? qsTr("Clear formatting") : qsTr("Clear all formatting")
        }
    }
}
