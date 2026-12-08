pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Dialog {
    id: root

    required property var definitions
    required property var savedSettings
    required property bool writable
    required property bool busy
    required property string errorText
    required property int barHeight
    required property bool vertical
    required property bool showSeconds

    property string instanceId: ""
    property var initial: ({})
    property var draft: ({})
    property bool saveAttempted: false
    readonly property var current: TimeWidgetSettings.valid(savedSettings)
        ? Object.assign({}, TimeWidgetSettings.legacyDefaults, savedSettings) : null
    readonly property bool stale: !same(current, initial)
    readonly property bool editable: writable && !busy && !stale
    readonly property bool validDraft: {
        for (const row of rows.children) {
            if (row.visible && row.validationError)
                return false;
        }
        return TimeWidgetSettings.valid(draft);
    }
    signal settingsRequested(var settings)

    function same(a, b) {
        return !!a && !!b && Object.keys(a).length === Object.keys(b).length
            && Object.keys(a).every(key => a[key] === b[key]);
    }

    function showSetting(definition) {
        if (draft.displayMode === "time" && ["dateStyle", "customDateFormat"].includes(definition.key))
            return false;
        if (definition.key === "emphasis" && draft.displayMode !== "date-time")
            return false;
        const condition = definition.visibleWhen;
        return !condition || draft[condition.key] === condition.equals;
    }

    function displayDefinition(definition) {
        if (definition.key !== "order")
            return definition;
        const stacked = vertical || draft.layout === "stacked";
        const labels = stacked
            ? { "time-first": qsTr("Time above date"), "date-first": qsTr("Date above time") }
            : { "time-first": qsTr("Time then date"), "date-first": qsTr("Date then time") };
        const options = Array.from(definition.options, option => ({ value: option.value, label: labels[option.value] }));
        return Object.assign({}, definition, { options });
    }

    function edit(id) {
        instanceId = id;
        if (!current || !writable || busy || definitions.length === 0)
            return;
        initial = current;
        draft = Object.assign({}, current);
        saveAttempted = false;
        open();
    }

    function finishSave() {
        if (opened && saveAttempted && same(current, draft))
            close();
    }
    onCurrentChanged: { if (saveAttempted) Qt.callLater(finishSave); }
    onClosed: instanceId = ""
    objectName: "barTimeWidgetDialog"
    title: qsTr("Date & Time")
    modal: true
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(540, parent ? parent.width - 16 : 540)
    closePolicy: Popup.CloseOnEscape

    height: Math.min(implicitHeight, parent ? parent.height - 16 : implicitHeight)

    contentItem: ColumnLayout {
        spacing: 12

        TimeWidget {
            objectName: "barTimeDraftPreview"
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: root.vertical ? root.barHeight : Math.max(1, root.availableWidth)
            Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
            Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
            vertical: root.vertical
            widgetSettings: root.draft
            currentTime: new Date(1991, 8, 17, 15, 42, 8)
            clockRunning: false
            showSeconds: root.showSeconds
            interactive: false
            keyboardNavigationEnabled: false
        }

        ScrollView {
            id: scroll
            objectName: "barTimeFields"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.preferredHeight: rows.implicitHeight
            Layout.minimumHeight: 0
            clip: true
            contentWidth: availableWidth
            contentHeight: rows.implicitHeight
            ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

            ColumnLayout {
                id: rows
                width: Math.max(0, scroll.availableWidth - scroll.effectiveScrollBarWidth)
                Repeater {
                    model: root.visible ? root.definitions : []
                    delegate: SchemaSettingRow {
                        required property var modelData
                        Layout.fillWidth: true
                        definition: root.displayDefinition(modelData)
                        settingValue: root.draft[settingKey]
                        liveTextEdits: true
                        controlsEnabled: root.editable
                        visible: root.showSetting(modelData)
                        onValueEdited: value => {
                            const next = Object.assign({}, root.draft, { [settingKey]: value });
                            if (settingKey === "customDateFormat" && !TimeWidgetSettings.valid(next)) {
                                validationError = qsTr("Use a date format without control characters.");
                                return;
                            }
                            root.draft = next;
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: !root.writable ? qsTr("This widget is unavailable for editing.")
                : root.stale ? qsTr("This widget changed. Reopen its settings to use the latest values.")
                : root.saveAttempted ? root.errorText : ""
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.errorContainerForeground
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    footer: DialogButtonBox {
        Button {
            text: qsTr("Cancel")
            DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            onClicked: root.close()
        }
        Button {
            objectName: "saveBarTimeWidget"
            text: root.busy && root.saveAttempted ? qsTr("Saving…") : qsTr("Save")
            DialogButtonBox.buttonRole: DialogButtonBox.ApplyRole
            highlighted: true
            enabled: root.editable && root.validDraft && !root.same(root.current, root.draft)
            onClicked: {
                root.saveAttempted = true;
                root.settingsRequested(root.draft);
            }
        }
    }
}
