pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI
import "KeyboardLayouts.js" as Layouts

SettingsDialog {
    id: root

    required property var allValues
    required property bool writable
    required property bool busy
    property bool pendingInput: false
    property bool pendingCategory: false
    property string errorMessage: ""
    property bool applied: false
    property bool deviceMode: false
    property var device: null
    signal saveRequested(var values)
    signal deviceDraftRequested(string id, var overrides)
    signal advancedRequested()

    property var initial: null
    property var originalDevice: null
    property var defaults: null
    property bool inheritLayouts: false
    property bool inheritOptions: false
    property var editedRows: []
    readonly property var rows: inheritLayouts && defaults && standardKeymap
        ? Layouts.readRows(defaults, catalog) : editedRows
    readonly property bool standardKeymap: !!initial && !initial.file && (!initial.rules || initial.rules === "evdev")
    property int selected: 0
    property string shortcut: ""
    property bool adding: false
    property bool submitting: false
    property string failure: ""
    readonly property var current: Layouts.snapshot(allValues)
    readonly property var catalog: visible ? Array.from(KeyboardLayoutCatalog.layouts) : []
    readonly property var shortcuts: visible ? shortcutChoices() : []
    readonly property string displayedShortcut: inheritOptions
        ? Layouts.groupOptions(defaults?.options ?? "").join(",") : shortcut
    readonly property var patch: Layouts.patch(initial, rows, shortcut)
    readonly property var overrides: deviceMode && initial && originalDevice
        ? Layouts.deviceOverrides(originalDevice.overrides, initial, patch, inheritLayouts, inheritOptions) : null
    readonly property var candidate: {
        if (deviceMode)
            return Layouts.effective(defaults, overrides);
        return initial ? Object.assign({}, initial, {
            layout: patch["hyprland.input.kb_layout"] ?? initial.layout,
            variant: patch["hyprland.input.kb_variant"] ?? initial.variant,
            options: patch["hyprland.input.kb_options"] ?? initial.options
        }) : null;
    }
    readonly property string unavailable: {
        if (!initial || !current)
            return qsTr("Keyboard settings are unavailable. Reopen after the configuration loads.");
        if (deviceMode && (device?.kind !== "keyboard" || JSON.stringify(device) !== JSON.stringify(originalDevice)
                || JSON.stringify(current) !== JSON.stringify(defaults)))
            return qsTr("This keyboard or its global settings changed. Reopen the profile to continue.");
        if (initial.file)
            return qsTr("A custom keymap controls this keyboard. Its file and your layout settings will be preserved.");
        if (initial.rules && initial.rules !== "evdev")
            return qsTr("This keyboard uses custom rules. Use the advanced settings to edit them.");
        if (pendingInput)
            return qsTr("Save or discard your Input draft before changing layouts.");
        if (pendingCategory)
            return qsTr("Save or discard the Input & Gestures category draft before changing layouts.");
        if (!writable)
            return qsTr("Keyboard settings are read-only. Check the managed configuration in Input.");
        if (!deviceMode && !submitting && JSON.stringify(current) !== JSON.stringify(initial))
            return qsTr("Keyboard settings changed elsewhere. Reopen to load the current layouts.");
        return "";
    }
    readonly property string blocked: unavailable || (rows.length ? ""
        : qsTr("These layouts could not be matched to the system catalog. Review them in advanced settings."))
    readonly property bool editable: !busy && !submitting && !blocked
    readonly property bool canEditLayouts: editable && !inheritLayouts
    readonly property bool changed: deviceMode
        ? !!overrides && JSON.stringify(overrides) !== JSON.stringify(originalDevice.overrides)
        : Object.keys(patch).length > 0
    readonly property string validationError: {
        if (!visible || !changed || blocked)
            return "";
        if (overrides && ["kb_layout", "kb_variant", "kb_options"].some(key => overrides[key]?.length > 256))
            return qsTr("Each keyboard profile field must fit in 256 characters. Shorten it or use global settings.");
        return KeyboardLayoutCatalog.inspect(candidate.layout, candidate.variant, candidate.model, candidate.options).error;
    }
    readonly property var selection: adding ? picker.selection : rows[selected] ?? null
    readonly property var preview: visible && selection && candidate && standardKeymap
        ? KeyboardLayoutCatalog.preview(selection.code, selection.variant, candidate.model, candidate.options) : null
    readonly property bool canAdd: canEditLayouts && adding && rows.length < 4 && !!selection && preview?.error === ""
    readonly property bool canSave: editable && !adding && changed && !validationError

    function shortcutChoices() {
        const choices = [{id: "", name: qsTr("None")}];
        const installed = Array.from(KeyboardLayoutCatalog.shortcuts);
        const common = ["grp:alt_shift_toggle", "grp:ctrl_shift_toggle", "grp:win_space_toggle"];
        for (const id of common) {
            const match = installed.find(item => item.id === id);
            if (match)
                choices.push(match);
        }
        choices.push(...installed.filter(item => !common.includes(item.id)));
        const existing = Layouts.groupOptions((inheritOptions ? defaults : initial)?.options ?? "");
        if (existing.length > 1 || (existing.length === 1 && !choices.some(item => item.id === existing[0]))) {
            const names = existing.map(id => installed.find(item => item.id === id)?.name || id);
            choices.push({id: existing.join(","), name: qsTr("Keep existing (%1)").arg(names.join(", "))});
        }
        return choices;
    }

    function addSelected() {
        if (!canAdd)
            return;
        const row = selection;
        editedRows = rows.concat([row]);
        selected = rows.length - 1;
        adding = false;
    }

    function move(index, to) {
        if (!canEditLayouts || adding || index < 0 || index >= rows.length || to < 0 || to >= rows.length)
            return;
        const next = rows.slice();
        next.splice(to, 0, next.splice(index, 1)[0]);
        editedRows = next;
        selected = to;
    }

    function remove(index) {
        if (!canEditLayouts || adding || rows.length === 1 || index < 0 || index >= rows.length)
            return;
        editedRows = rows.filter((item, i) => i !== index);
        selected = Math.min(selected > index ? selected - 1 : selected, rows.length - 1);
    }

    function save() {
        if (!canSave)
            return;
        failure = "";
        if (deviceMode) {
            deviceDraftRequested(originalDevice.id, overrides);
            return;
        }
        submitting = true;
        saveRequested(patch);
        Qt.callLater(finishSave);
    }

    function finishSave() {
        if (!submitting || busy)
            return;
        submitting = false;
        if (JSON.stringify(current) !== JSON.stringify(candidate)) {
            failure = errorMessage || qsTr("The layouts were not saved. Review your settings and try again.");
        } else if (errorMessage || !applied) {
            initial = current;
            failure = errorMessage || qsTr("Saved. Check the apply status in Input before using the new layouts.");
        } else {
            accept();
        }
    }

    objectName: deviceMode ? "deviceKeyboardLayoutsDialog" : "keyboardLayoutsDialog"
    title: adding ? qsTr("Add a keyboard layout") : qsTr("Keyboard layouts")
    parent: Overlay.overlay
    anchors.centerIn: parent
    modal: true
    width: Math.min(700, parent ? parent.width - 16 : 700)
    height: Math.min(implicitHeight, parent ? parent.height - 16 : implicitHeight)
    padding: 18
    closePolicy: submitting ? Popup.NoAutoClose : Popup.CloseOnEscape
    onAboutToShow: {
        submitting = false;
        failure = "";
        defaults = current;
        originalDevice = deviceMode && device ? JSON.parse(JSON.stringify(device)) : null;
        initial = deviceMode ? Layouts.effective(defaults, originalDevice?.overrides) : current;
        inheritLayouts = deviceMode && originalDevice?.overrides?.kb_layout === undefined
            && originalDevice?.overrides?.kb_variant === undefined;
        inheritOptions = deviceMode && originalDevice?.overrides?.kb_options === undefined;
        selected = 0;
        adding = false;
        shortcut = Layouts.groupOptions(initial?.options ?? "").join(",");
        editedRows = standardKeymap
            ? Layouts.readRows(initial, Array.from(KeyboardLayoutCatalog.layouts)) : [];
    }
    onBusyChanged: if (submitting && !busy) Qt.callLater(finishSave)
    onPatchChanged: if (!submitting) failure = ""
    onAddingChanged: (body.contentItem as Flickable).contentY = 0

    contentItem: SettingsScrollView {
        id: body
        implicitHeight: content.implicitHeight
        contentWidth: availableWidth
        clip: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: content
            width: body.availableWidth - 10
            spacing: 12

            Label {
                Layout.fillWidth: true
                visible: root.deviceMode
                text: root.originalDevice?.selector ?? ""
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.weight: Font.DemiBold
                color: ShellTheme.primary
            }

            Label {
                objectName: "keyboardLayoutFeedback"
                Layout.fillWidth: true
                text: root.failure || root.blocked || root.validationError
                visible: text.length > 0
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                color: ShellTheme.onSurface
            }

            ShellCheckBox {
                objectName: "inheritDeviceLayouts"
                visible: root.deviceMode && !root.adding
                enabled: !root.busy && !root.unavailable
                text: qsTr("Use global layouts and variants")
                checked: root.inheritLayouts
                onToggled: {
                    root.selected = 0;
                    root.inheritLayouts = checked;
                }
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !root.adding && root.rows.length > 0
                Label {
                    Layout.fillWidth: true
                    text: root.deviceMode ? qsTr("The first layout is primary.")
                        : qsTr("The first layout is primary. Device overrides take precedence.")
                    wrapMode: Text.Wrap
                    color: ShellTheme.onSurfaceMuted
                }
                ShellButton {
                    objectName: "addKeyboardLayout"
                    text: root.rows.length >= 4 ? qsTr("4 of 4 layouts") : qsTr("Add layout")
                    enabled: root.canEditLayouts && root.rows.length < 4
                    onClicked: root.adding = true
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: !root.adding
                spacing: 3

                Repeater {
                    model: root.rows
                    delegate: RowLayout {
                        id: row
                        required property int index
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 4

                        ShellItemDelegate {
                            objectName: "layoutRow-" + row.index
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Layout.preferredHeight: 42
                            selectedOption: row.index === root.selected
                            Accessible.name: row.modelData.name
                            contentItem: RowLayout {
                                Label {
                                    Layout.preferredWidth: 42
                                    text: row.modelData.code.toUpperCase()
                                    color: row.index === root.selected ? ShellTheme.primary : ShellTheme.onSurfaceMuted
                                    font.weight: Font.DemiBold
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: row.modelData.name
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: ShellTheme.onSurface
                                }
                            }
                            onClicked: root.selected = row.index
                        }
                        component RowAction: ShellToolButton {
                            implicitWidth: 40
                            implicitHeight: 40
                            font.pixelSize: 19
                            ToolTip.visible: hovered
                            ToolTip.text: Accessible.name
                            ToolTip.delay: 500
                        }
                        RowAction {
                            objectName: "layoutUp-" + row.index
                            text: "↑"
                            Accessible.name: qsTr("Move %1 up").arg(row.modelData.name)
                            enabled: root.canEditLayouts && row.index > 0
                            onClicked: root.move(row.index, row.index - 1)
                        }
                        RowAction {
                            objectName: "layoutDown-" + row.index
                            text: "↓"
                            Accessible.name: qsTr("Move %1 down").arg(row.modelData.name)
                            enabled: root.canEditLayouts && row.index < root.rows.length - 1
                            onClicked: root.move(row.index, row.index + 1)
                        }
                        RowAction {
                            objectName: "layoutRemove-" + row.index
                            text: "×"
                            Accessible.name: qsTr("Remove %1").arg(row.modelData.name)
                            enabled: root.canEditLayouts && root.rows.length > 1
                            onClicked: root.remove(row.index)
                        }
                    }
                }
            }

            ShellCheckBox {
                objectName: "inheritDeviceOptions"
                visible: root.deviceMode && !root.adding
                enabled: !root.busy && !root.unavailable
                text: qsTr("Use global keyboard options")
                checked: root.inheritOptions
                onToggled: root.inheritOptions = checked
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !root.adding && root.rows.length > 0
                Label {
                    text: qsTr("Switch layouts with")
                    color: ShellTheme.onSurface
                }
                ShellComboBox {
                    objectName: "layoutShortcut"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Layout.preferredWidth: 260
                    implicitHeight: 40
                    enabled: root.editable && !root.inheritOptions
                    model: root.shortcuts
                    textRole: "name"
                    currentIndex: root.shortcuts.findIndex(item => item.id === root.displayedShortcut)
                    Accessible.name: qsTr("Switch layouts with")
                    onActivated: index => root.shortcut = root.shortcuts[index].id
                }
            }

            Label {
                Layout.fillWidth: true
                visible: root.deviceMode && !root.adding && !root.unavailable
                text: {
                    if (!root.inheritOptions)
                        return qsTr("This keyboard keeps its own shortcut and key remaps. Choose None to disable the switching shortcut.");
                    if (root.originalDevice?.overrides?.kb_options !== undefined)
                        return qsTr("Using global options replaces this keyboard’s shortcut and other local key remaps.");
                    return qsTr("Turn off global keyboard options to choose a separate switching shortcut. Other key remaps are copied too.");
                }
                wrapMode: Text.Wrap
                color: ShellTheme.onSurfaceMuted
            }

            KeyboardLayoutPicker {
                id: picker
                Layout.fillWidth: true
                visible: root.adding
                catalog: root.catalog
                chosen: root.rows
                onAddRequested: root.addSelected()
            }

            RowLayout {
                Layout.fillWidth: true
                visible: !!root.preview
                Label {
                    Layout.fillWidth: true
                    text: root.selection?.name ?? ""
                    textFormat: Text.PlainText
                    font.weight: Font.DemiBold
                    color: ShellTheme.onSurface
                    elide: Text.ElideRight
                }
                Label {
                    text: qsTr("⇧  Shift")
                    color: ShellTheme.primary
                }
            }

            KeyboardLayoutPreview {
                objectName: "keyboardLayoutPreview"
                Layout.fillWidth: true
                visible: !!root.preview
                preview: root.preview
            }

            ShellButton {
                visible: !root.deviceMode && !root.adding && !root.changed && !root.submitting
                flat: true
                text: qsTr("Advanced keyboard settings…")
                onClicked: {
                    root.reject();
                    root.advancedRequested();
                }
            }
        }
    }

    footer: RowLayout {
        spacing: 8
        ShellButton {
            objectName: "cancelKeyboardLayouts"
            Layout.fillWidth: true
            Layout.leftMargin: 16
            Layout.bottomMargin: 14
            enabled: !root.submitting
            text: root.adding ? qsTr("Back") : qsTr("Cancel")
            onClicked: {
                if (root.adding)
                    root.adding = false;
                else
                    root.reject();
            }
        }
        ShellButton {
            objectName: root.adding ? "confirmAddLayout" : root.deviceMode ? "applyDeviceKeyboardLayouts" : "saveKeyboardLayouts"
            Layout.fillWidth: true
            Layout.rightMargin: 16
            Layout.bottomMargin: 14
            text: root.adding ? qsTr("Add") : root.deviceMode ? qsTr("Update draft")
                  : root.submitting ? qsTr("Saving…") : qsTr("Save layouts")
            enabled: root.adding ? root.canAdd : root.canSave
            highlighted: true
            onClicked: root.adding ? root.addSelected() : root.save()
        }
    }
}
