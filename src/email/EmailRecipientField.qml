pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "EmailRecipients.js" as Recipients

FocusScope {
    id: root

    required property string caption
    required property bool compact
    required property bool readOnly
    required property string text
    required property var warnings
    property string placeholderText: ""
    property var candidates: []
    property var contactCandidates: []
    property bool pickerAvailable: false
    property bool pickerBusy: false
    signal pickRequested()
    property var excludedKeys: []
    readonly property bool suggestionsOpen: menu.visible
    property bool offering: false
    property string selectedKey: ""
    readonly property var suggestions: {
        if (!offering || readOnly || !visible || !input.activeFocus || inputMethodComposing || entryError)
            return [];
        const excluded = chips.filter((_, index) => index !== editIndex).map(item => item.key);
        if (editing && tail)
            excluded.push(Recipients.parse(tail).key);
        return Recipients.suggestions(candidates, input.text, excluded.concat(excludedKeys), contactCandidates);
    }
    readonly property int highlightedIndex: suggestions.findIndex(item => item.key === selectedKey)
    readonly property int length: text.length
    readonly property bool inputMethodComposing: input.inputMethodComposing
    readonly property bool editing: editIndex >= 0
    readonly property int chipCount: chips.length
    readonly property var recipients: {
        const items = chips.slice();
        if (editing)
            items[editIndex] = Recipients.parse(input.text);
        if (tail.trim())
            items.push(Recipients.parse(tail));
        return items;
    }
    readonly property bool checkingTail: tail.trim().length > 0 && (!input.activeFocus || reviewTail || editing)
    property string entryError: ""
    property var chips: []
    property string tail: ""
    property int editIndex: -1
    property string beforeEdit: ""
    property bool reviewTail: false
    property bool updating: false
    property string previous: ""
    property int offset: 0
    readonly property real fieldWidth: width - (pickerAvailable ? pick.implicitWidth + 4 : 0)
    readonly property int capacity: Math.max(1, Math.floor((fieldWidth - 140) / 150))
    readonly property bool paged: chipCount > capacity
    readonly property int first: Math.min(offset, Math.max(0, chipCount - capacity))
    readonly property real room: Math.max(64, fieldWidth - (paged ? 70 : 16) - Math.min(154, fieldWidth * 0.29))
    readonly property real chipWidth: Math.min(210, Math.floor(room / Math.max(1, Math.min(capacity, chipCount))) - 4)

    implicitHeight: compact ? 34 : 42
    Layout.fillWidth: true
    Layout.minimumWidth: 0
    Component.onCompleted: restore()
    onTextChanged: if (!updating) restore()
    onActiveFocusChanged: {
        if (!activeFocus && !updating && !readOnly && !inputMethodComposing)
            acceptEntry(false);
    }

    function fill(value) {
        previous = value;
        if (input.text !== value)
            input.text = value;
    }

    // Parse the display separately so merely opening a legacy draft never
    // rewrites its original delimiters, whitespace or incomplete addresses.
    function restore() {
        offering = false;
        updating = true;
        const parsed = Recipients.segments(text);
        const part = Recipients.parse(parsed.tail);
        editIndex = -1;
        chips = parsed.tokens.map(raw => Recipients.parse(raw)).concat(part.valid ? [part] : []);
        tail = part.valid ? "" : parsed.tokens.length ? parsed.tail.replace(/^\s+/, "") : parsed.tail;
        fill(tail);
        reviewTail = !!tail.trim();
        entryError = "";
        offset = 0;
        updating = false;
    }

    function serialize(parts) {
        const spaced = parts.join(", ");
        // Existing drafts may have used every available character.
        return spaced.length <= 4096 ? spaced : parts.join(",");
    }

    function changed() {
        if (updating || readOnly || inputMethodComposing)
            return;
        const value = input.text;
        // Reject the whole edit before the draft reaches the single-line
        // storage boundary. The other fields can still autosave.
        if (value.length > 4096 || /[\x00-\x08\x0b\x0c\x0e-\x1f\x7f-\x9f]/.test(value)) {
            rejectEntry(value.length > 4096 ? qsTr("Entry too long. Limit each field to 4,096 characters.")
                                           : qsTr("Entry contains an unsupported control character."));
            return;
        }
        const pieces = Recipients.segments(value);
        const parts = chips.map(item => item.raw);
        let rest = pieces.tail;
        if (pieces.tokens.length || chipCount)
            rest = rest.replace(/^\s+/, "");
        const entered = rest ? pieces.tokens.concat(rest) : pieces.tokens;
        if (editing)
            parts.splice(editIndex, 1, ...entered);
        else
            parts.push(...entered);
        if (editing && tail)
            parts.push(tail);
        const combined = serialize(parts);
        if (combined.length > 4096) {
            rejectEntry(qsTr("Entry too long. Limit each field to 4,096 characters."));
            return;
        }
        updating = true;
        entryError = "";
        if (editing) {
            fill(/[\r\n\t\u2028\u2029]/.test(value) ? serialize(entered) : value);
        } else {
            const pasted = value.length > previous.length + 1;
            if (pieces.tokens.length || pasted) {
                const additions = pieces.tokens.map(raw => Recipients.parse(raw));
                const last = Recipients.parse(rest);
                if (last.valid) {
                    additions.push(last);
                    rest = "";
                }
                chips = chips.concat(additions);
                offset = Math.max(0, chipCount - capacity);
            }
            tail = rest;
            reviewTail = pasted;
            fill(rest);
        }
        text = combined;
        updating = false;
        selectedKey = "";
        offering = input.activeFocus && !!input.text.trim();
    }

    function rejectEntry(reason) {
        updating = true;
        entryError = reason;
        fill(previous);
        updating = false;
    }

    function acceptEntry(explicit) {
        if (readOnly || inputMethodComposing || updating)
            return;
        offering = false;
        updating = true;
        if (editing) {
            const items = chips.slice();
            items.splice(editIndex, 1, ...Recipients.split(input.text).map(raw => Recipients.parse(raw)));
            chips = items;
            editIndex = -1;
            fill(tail);
        } else if (tail.trim() && (explicit || Recipients.parse(tail).valid)) {
            chips = chips.concat([Recipients.parse(tail)]);
            offset = Math.max(0, chipCount - capacity);
            tail = "";
            fill("");
        }
        reviewTail = true;
        updating = false;
    }

    function appendPicked(raw) {
        if (readOnly || editing || inputMethodComposing || updating || !visible)
            return qsTr("Choose a recipient again when this field is ready.");
        const item = Recipients.parse(raw);
        if (!item.valid || Recipients.split(raw).length !== 1)
            return qsTr("Contacts returned an invalid address.");
        if (excludedKeys.includes(item.key) || recipients.some(row => row.key === item.key))
            return qsTr("This address is already a recipient.");
        // Keep unfinished text after the new chip, even a half-quoted name.
        const parts = chips.map(chip => chip.raw).concat(item.raw);
        if (tail)
            parts.push(tail);
        const value = serialize(parts);
        if (value.length > 4096)
            return qsTr("Entry too long. Limit each field to 4,096 characters.");
        text = value;
        offset = Math.max(0, chipCount - capacity);
        input.forceActiveFocus(Qt.TabFocusReason);
        return "";
    }

    function chooseSuggestion(key) {
        const item = suggestions.find(row => row.key === key);
        if (!item)
            return;
        // Use the regular input path for field limits, serialization and autosave.
        input.text = item.raw;
        if (!entryError)
            acceptEntry(true);
    }

    function edit(index) {
        if (readOnly || editing || !chips[index])
            return;
        offering = false;
        updating = true;
        beforeEdit = text;
        editIndex = index;
        fill(chips[index].raw);
        updating = false;
        input.forceActiveFocus(Qt.TabFocusReason);
        input.selectAll();
    }

    function revert() {
        if (!editing)
            return;
        updating = true;
        const index = editIndex;
        editIndex = -1;
        text = beforeEdit;
        fill(tail);
        entryError = "";
        updating = false;
        focusAt(index);
    }

    function focusAt(index) {
        if (index >= chipCount || index < 0) {
            input.forceActiveFocus(Qt.TabFocusReason);
            return;
        }
        if (index < first || index >= first + capacity)
            offset = Math.max(0, index - capacity + 1);
        Qt.callLater(() => {
            const item = visibleChips.itemAt(index - first) as RecipientChip;
            if (item && !editing)
                item.focusChip();
        });
    }

    function removeAt(index) {
        if (readOnly || editing || !chips[index])
            return;
        const items = chips.slice();
        items.splice(index, 1);
        const parts = items.map(item => item.raw);
        if (tail)
            parts.push(tail);
        updating = true;
        chips = items;
        text = serialize(parts);
        entryError = "";
        updating = false;
        focusAt(index);
    }

    component AddressTip: ToolTip {
        id: tip
        delay: 450
        width: Math.min(380, root.Window.width - 16, implicitWidth)
        contentItem: Label {
            text: tip.text
            textFormat: Text.PlainText
            wrapMode: Text.WrapAnywhere
            maximumLineCount: 12
            elide: Text.ElideRight
            color: ShellTheme.onSurface
        }
        background: Rectangle {
            color: ShellTheme.floating
            border.color: ShellTheme.outline
            radius: ControlMetrics.fieldRadius
        }
    }

    Popup {
        id: menu
        objectName: root.objectName + "Suggestions"
        readonly property int rowHeight: root.compact ? 44 : 52
        property real above: 0
        readonly property real below: root.Window.height - above - root.height - 2 * (margins + 3)
        onAboutToShow: above = root.mapToItem(null, 0, 0).y - margins - 3
        visible: root.suggestions.length > 0
        focus: false
        closePolicy: Popup.CloseOnPressOutsideParent
        onClosed: {
            root.selectedKey = "";
            if (root.suggestions.length)
                root.offering = false;
        }
        y: below >= height ? root.height + 3 : -height - 3
        width: Math.min(root.width, 420)
        margins: 6
        padding: ControlMetrics.precise ? 3 : 5
        height: Math.min(rowHeight * root.suggestions.length + 2 * padding, Math.max(above, below))
        enter: ShellPopupEnter {}
        background: Rectangle {
            radius: ControlMetrics.menuRadius
            color: ShellTheme.floating
            border.color: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.outlineStrong
        }
        contentItem: ListView {
            id: matches
            clip: true
            model: root.suggestions
            currentIndex: root.highlightedIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
            delegate: ShellItemDelegate {
                id: option
                required property int index
                required property var modelData
                objectName: root.objectName + "Suggestion-" + index
                focusPolicy: Qt.NoFocus
                width: matches.width
                height: menu.rowHeight
                horizontalPadding: 10
                verticalPadding: 3
                highlighted: root.highlightedIndex === index
                selectedOption: highlighted
                readonly property string sourceName: modelData.fromContacts ? qsTr("Contacts") : qsTr("Recent")
                Accessible.name: modelData.raw + " · " + sourceName
                Accessible.selected: highlighted
                onClicked: root.chooseSuggestion(modelData.key)
                AddressTip {
                    visible: (option.hovered || option.highlighted) && (nameText.truncated || addressText.truncated)
                    text: option.modelData.raw
                }
                contentItem: ColumnLayout {
                    spacing: 1
                    Label {
                        id: nameText
                        Layout.fillWidth: true
                        visible: option.modelData.label !== option.modelData.address
                        text: option.modelData.label
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: ShellTheme.onSurface
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            id: addressText
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            text: option.modelData.address
                            textFormat: Text.PlainText
                            elide: Text.ElideMiddle
                            font.pixelSize: 13
                            color: ShellTheme.onSurface
                        }
                        Label {
                            text: option.sourceName
                            font.pixelSize: 11
                            color: ShellTheme.onSurfaceMuted
                        }
                    }
                }
            }
        }
    }

    ControlSurface {
        anchors.fill: parent
        field: true
        focused: root.activeFocus
    }

    component SmallButton: EmailButton {
        implicitWidth: root.compact ? 23 : 28
        implicitHeight: root.height - 8
        horizontalPadding: 0
        verticalPadding: 0
        flat: true
        font.pixelSize: 18
    }

    component RecipientChip: Rectangle {
        id: chip
        required property int index
        required property var modelData
        readonly property int position: root.first + index
        readonly property string problem: root.warnings[position] || ""
        readonly property bool invalid: !modelData.valid
        readonly property color ink: invalid ? ShellTheme.errorContainerForeground
            : problem ? ShellTheme.warningContainerForeground : ShellTheme.primaryContainerForeground

        function focusChip() { button.forceActiveFocus(Qt.TabFocusReason); }
        implicitHeight: root.height - 10
        implicitWidth: Math.min(root.chipWidth, label.implicitWidth + remove.width + 17)
        color: invalid ? ShellTheme.errorContainer : problem ? ShellTheme.warningContainer : ShellTheme.primaryContainer
        radius: ControlMetrics.fluid ? height / 2 : Math.min(10, ControlMetrics.fieldRadius)
        border.width: button.visualFocus ? ControlMetrics.focusWidth : 1
        border.color: button.visualFocus ? ControlMetrics.focusColor
            : invalid ? ShellTheme.errorOutline : problem ? ShellTheme.warningOutline : ShellTheme.overlay(ink, 0.18, color)
        Keys.onPressed: event => {
            if (root.readOnly)
                return;
            switch (event.key) {
            case Qt.Key_Left: root.focusAt(Math.max(0, position + (button.mirrored ? 1 : -1))); break;
            case Qt.Key_Right: root.focusAt(Math.max(0, position + (button.mirrored ? -1 : 1))); break;
            case Qt.Key_Home: root.focusAt(0); break;
            case Qt.Key_End: root.focusAt(root.chipCount); break;
            case Qt.Key_Delete: case Qt.Key_Backspace:
                if (!event.isAutoRepeat)
                    root.removeAt(position);
                break;
            case Qt.Key_F2: root.edit(position); break;
            default: return;
            }
            event.accepted = true;
        }
        RowLayout {
            anchors.fill: parent
            anchors.margins: 1
            spacing: 0
            AbstractButton {
                id: button
                objectName: root.objectName + "Chip-" + chip.position
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Layout.fillHeight: true
                enabled: !root.readOnly
                hoverEnabled: true
                activeFocusOnTab: true
                horizontalPadding: 7
                verticalPadding: 0
                background: null
                Accessible.name: [root.caption, chip.modelData.raw, chip.problem].filter(Boolean).join(" · ")
                Accessible.description: qsTr("Enter to edit, Delete to remove")
                Keys.onReturnPressed: root.edit(chip.position)
                Keys.onEnterPressed: root.edit(chip.position)
                onClicked: root.edit(chip.position)
                AddressTip {
                    visible: button.hovered || button.visualFocus
                    text: [chip.modelData.raw, chip.problem].filter(Boolean).join(" · ")
                }
                contentItem: Label {
                    id: label
                    text: (chip.problem ? "!  " : "") + chip.modelData.label
                    textFormat: Text.PlainText
                    color: chip.ink
                    elide: Text.ElideMiddle
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: root.compact ? 12 : 13
                    font.weight: Font.Medium
                    font.underline: button.hovered
                }
            }
            SmallButton {
                id: remove
                objectName: root.objectName + "Remove-" + chip.position
                text: "×"
                implicitHeight: chip.height - 2
                implicitWidth: root.compact ? 21 : 25
                activeFocusOnTab: false
                enabled: !root.readOnly
                Accessible.name: qsTr("Remove %1").arg(chip.modelData.raw)
                onClicked: root.removeAt(chip.position)
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.leftMargin: 6
        anchors.rightMargin: 6
        spacing: 4
        SmallButton {
            objectName: root.objectName + "Previous"
            visible: root.paged && !root.editing
            enabled: root.first > 0
            text: mirrored ? "›" : "‹"
            Accessible.name: qsTr("Previous recipients")
            onClicked: root.focusAt(Math.max(0, root.first - 1))
        }
        Repeater {
            id: visibleChips
            model: root.editing ? [] : root.chips.slice(root.first, root.first + root.capacity)
            delegate: RecipientChip {}
        }
        SmallButton {
            objectName: root.objectName + "Next"
            visible: root.paged && !root.editing
            enabled: root.first + root.capacity < root.chipCount
            text: mirrored ? "‹" : "›"
            Accessible.name: qsTr("Next recipients")
            onClicked: root.focusAt(root.first + root.capacity)
        }
        ShellTextField {
            id: input
            objectName: root.objectName + "Input"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            Layout.fillHeight: true
            background: null
            padding: 3
            focus: true
            readOnly: root.readOnly
            selectByMouse: true
            font.pixelSize: 15
            placeholderText: root.chipCount ? "" : root.placeholderText
            color: root.warnings[root.editing ? root.editIndex : root.chipCount] ? ShellTheme.error : ShellTheme.onSurface
            Accessible.name: root.editing ? qsTr("Edit %1 recipient").arg(root.caption) : root.caption
            Accessible.description: root.suggestionsOpen
                ? root.suggestions[root.highlightedIndex]?.raw || qsTr("Use Up or Down to select an address, then press Enter.")
                : root.warnings[root.editing ? root.editIndex : root.chipCount] || qsTr("Separate addresses with commas or semicolons")
            onTextChanged: root.changed()
            onInputMethodComposingChanged: if (!inputMethodComposing) root.changed()
            onAccepted: root.acceptEntry(true)
            Keys.onPressed: event => {
                if (readOnly || inputMethodComposing)
                    return;
                if (!root.editing && root.chipCount && selectionStart === selectionEnd && cursorPosition === 0
                        && (event.key === Qt.Key_Left || event.key === Qt.Key_Backspace)) {
                    root.focusAt(root.chipCount - 1);
                    event.accepted = true;
                    return;
                }
                if (!root.suggestionsOpen || (event.modifiers & ~Qt.KeypadModifier))
                    return;
                const count = root.suggestions.length;
                const index = root.highlightedIndex;
                if (event.key === Qt.Key_Escape) {
                    root.offering = false;
                } else if (event.key === Qt.Key_Down) {
                    root.selectedKey = root.suggestions[(index + 1) % count].key;
                } else if (event.key === Qt.Key_Up) {
                    root.selectedKey = root.suggestions[index <= 0 ? count - 1 : index - 1].key;
                } else if (index >= 0 && [Qt.Key_Return, Qt.Key_Enter, Qt.Key_Tab].includes(event.key)) {
                    root.chooseSuggestion(root.selectedKey);
                } else {
                    return;
                }
                event.accepted = true;
            }
        }
        SmallButton {
            id: pick
            objectName: root.objectName + "Pick"
            visible: root.pickerAvailable && !root.editing
            enabled: !root.readOnly && !root.pickerBusy && !root.inputMethodComposing
            text: "+"
            Accessible.name: qsTr("Choose a %1 recipient from Contacts").arg(root.caption)
            ToolTip.text: Accessible.name
            ToolTip.visible: hovered
            Keys.onReturnPressed: event => { if (!event.isAutoRepeat) click(); }
            Keys.onEnterPressed: event => { if (!event.isAutoRepeat) click(); }
            onClicked: root.pickRequested()
        }
        SmallButton {
            visible: root.editing
            text: "×"
            Accessible.name: qsTr("Cancel recipient edit")
            onClicked: root.revert()
        }
        SmallButton {
            visible: root.editing
            text: "✓"
            Accessible.name: qsTr("Apply recipient edit")
            onClicked: {
                root.acceptEntry(true);
                input.forceActiveFocus(Qt.TabFocusReason);
            }
        }
    }
}
