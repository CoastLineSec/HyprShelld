pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

BarWidgetSettingsDialog {
    id: root

    required property int barHeight
    required property bool vertical
    required property bool showSeconds

    property var calendarSources: sharedChoices
    readonly property var calendarDefinition: Array.from(definitions || []).find(
        definition => definition.key === "sharedCalendars")
    current: TimeWidgetSettings.valid(savedSettings)
        ? Object.assign({}, TimeWidgetSettings.legacyDefaults, savedSettings) : null
    validDraft: {
        for (const row of rows.children) {
            if (row.visible && row.validationError)
                return false;
        }
        return TimeWidgetSettings.valid(draft);
    }
    saveButtonName: "saveBarTimeWidget"

    SharedCalendarChoices {
        id: sharedChoices
        active: root.calendarSources === sharedChoices && calendarPicker.visible && root.visible
    }

    function showSetting(definition) {
        if (draft.displayMode === "time" && ["dateStyle", "customDateFormat"].includes(definition.key))
            return false;
        if (definition.key === "stackAlignment")
            return draft.displayMode === "date-time" && (vertical || draft.layout === "stacked");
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

    objectName: "barTimeWidgetDialog"
    title: qsTr("Date & Time")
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

        SettingsScrollView {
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
                    model: root.visible ? Array.from(root.definitions).filter(
                        definition => definition.key !== "sharedCalendars") : []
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

                ColumnLayout {
                    id: calendarPicker
                    objectName: "clockSharedCalendars"
                    Layout.fillWidth: true
                    visible: !!root.calendarDefinition && root.showSetting(root.calendarDefinition)
                    readonly property var choices: visible && root.visible && root.calendarSources.available
                        ? Array.from(root.calendarSources.choices) : []
                    readonly property var selected: Array.from(root.draft.sharedCalendars || [])
                    readonly property var retained: {
                        const known = new Set(choices.map(choice => choice.sourceId));
                        return selected.filter(id => known.has(id));
                    }
                    readonly property int missing: selected.length - retained.length

                    function select(ids) {
                        root.draft = Object.assign({}, root.draft, {sharedCalendars: ids});
                    }

                    Label {
                        Layout.fillWidth: true
                        text: root.calendarDefinition?.label || ""
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        textFormat: Text.PlainText
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        text: !root.calendarSources.available ? qsTr("Shared calendars are unavailable.")
                            : calendarPicker.choices.length === 0 ? qsTr("Share calendars in Online Accounts to see them here.")
                            : root.calendarDefinition?.description || ""
                        color: palette.placeholderText
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                    }
                    ShellButton {
                        objectName: "clockClearMissingCalendars"
                        visible: calendarPicker.missing > 0
                        enabled: root.editable
                        text: root.calendarSources.available
                            ? qsTr("Remove unavailable calendars (%1)").arg(calendarPicker.missing)
                            : qsTr("Clear selection (%1)").arg(calendarPicker.missing)
                        onClicked: calendarPicker.select(calendarPicker.retained)
                    }
                    Repeater {
                        model: calendarPicker.choices
                        delegate: RowLayout {
                            id: choiceRow
                            required property var modelData
                            required property int index
                            Layout.fillWidth: true

                            Rectangle {
                                implicitWidth: 10
                                implicitHeight: 10
                                radius: width / 2
                                color: choiceRow.modelData.color
                            }
                            Label {
                                id: choiceLabel
                                Layout.fillWidth: true
                                text: choiceRow.modelData.cached
                                    ? qsTr("%1 · %2 · Cached").arg(choiceRow.modelData.name).arg(choiceRow.modelData.accountName)
                                    : qsTr("%1 · %2").arg(choiceRow.modelData.name).arg(choiceRow.modelData.accountName)
                                wrapMode: Text.Wrap
                                textFormat: Text.PlainText
                            }
                            ShellSwitch {
                                objectName: "clockSharedCalendar-" + choiceRow.index
                                Accessible.name: choiceLabel.text
                                checked: calendarPicker.selected.includes(choiceRow.modelData.sourceId)
                                enabled: root.editable && (checked ||
                                    calendarPicker.selected.length < TimeWidgetSettings.maximumSharedCalendars)
                                onClicked: {
                                    const id = choiceRow.modelData.sourceId;
                                    const ids = calendarPicker.selected;
                                    calendarPicker.select(checked ? ids.concat(id) : ids.filter(value => value !== id));
                                }
                            }
                        }
                    }
                }
            }
        }

        Label {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.feedback
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.errorContainerForeground
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
