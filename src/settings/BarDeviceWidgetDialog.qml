pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

BarWidgetSettingsDialog {
    id: root

    required property string factory
    required property string barEdge
    required property int barHeight
    readonly property bool vertical: FrameGeometry.vertical(barEdge)
    readonly property bool bluetooth: factory === "bluetooth"
    readonly property bool media: factory === "media"
    readonly property bool windowWidget: factory === "active-window"
    readonly property bool systemMonitor: factory === "system-monitor"
    readonly property bool choosesGpu: systemMonitor && (draft.showGpu === true || ["gpu", "all"].includes(draft.metrics))
    readonly property bool hidesMemory: systemMonitor && ["cpu", "gpu"].includes(draft.metrics)
    readonly property bool choosesStorage: systemMonitor && draft.showStorage === true
    property var gpuDevices: []
    property var storageDevices: []
    readonly property string widgetName: systemMonitor ? "SystemMonitor" : windowWidget ? "ActiveWindow"
        : media ? "Media" : bluetooth ? "Bluetooth" : "Audio"
    readonly property var defaults: systemMonitor ? SystemMonitorWidgetSettings.defaults
        : windowWidget ? ActiveWindowWidgetSettings.defaults : media ? MediaWidgetSettings.defaults
        : bluetooth ? BluetoothWidgetSettings.defaults : AudioWidgetSettings.defaults
    readonly property bool stackedReadout: systemMonitor ? (preview.item as SystemMonitorButton)?.stackedReadout ?? false
        : bluetooth ? (preview.item as BluetoothButton)?.stackedReadout ?? false
        : (preview.item as AudioButton)?.stackedReadout ?? false

    objectName: "bar" + widgetName + "WidgetDialog"
    title: systemMonitor ? qsTr("System Monitor widget")
        : windowWidget ? qsTr("Active Window widget") : media ? qsTr("Media Player widget")
        : bluetooth ? qsTr("Bluetooth widget") : factory === "microphone" ? qsTr("Microphone") : qsTr("Audio")
    saveButtonName: "saveBar" + widgetName + "Widget"
    current: {
        if (!savedSettings)
            return null;
        const values = Object.assign({}, defaults, savedSettings);
        return valid(values) ? values : null;
    }
    validDraft: valid(draft)

    SystemMonitorClient {
        monitorGpus: root.visible && root.choosesGpu
        monitorDrives: root.visible && root.choosesStorage
        active: monitorGpus || monitorDrives
        onReadingChanged: {
            // Keep the open picker stable while usage samples change.
            const cards = reading.gpus ?? [];
            if (cards.length !== root.gpuDevices.length || root.gpuDevices.some((card, index) =>
                    card.id !== cards[index].id || card.name !== cards[index].name))
                root.gpuDevices = Array.from(cards, card => ({ id: card.id, name: card.name }));
            const drives = reading.storage?.devices ?? [];
            if (drives.length !== root.storageDevices.length || root.storageDevices.some((drive, index) =>
                    drive.name !== drives[index].name || drive.model !== drives[index].model))
                root.storageDevices = Array.from(drives, drive => ({ name: drive.name, model: drive.model }));
        }
    }

    function gpuOptions() {
        const options = [{ value: "auto", label: qsTr("Automatic") }];
        for (const card of gpuDevices) {
            const duplicate = gpuDevices.some(other => other.id !== card.id && other.name === card.name);
            options.push({ value: card.id, label: duplicate ? card.id + " · " + card.name : card.name });
        }
        if (draft.gpuDevice && !options.some(option => option.value === draft.gpuDevice))
            options.push({ value: draft.gpuDevice, label: qsTr("%1 (unavailable)").arg(draft.gpuDevice) });
        return options;
    }

    function storageOptions() {
        const options = [{ value: "auto", label: qsTr("Automatic") }, { value: "all", label: qsTr("All drives") }];
        for (const drive of storageDevices)
            options.push({ value: drive.name, label: drive.model ? drive.name + " · " + drive.model : drive.name });
        if (draft.storageDevice && !options.some(option => option.value === draft.storageDevice))
            options.push({ value: draft.storageDevice, label: qsTr("%1 (unavailable)").arg(draft.storageDevice) });
        return options;
    }

    function valid(values) {
        return systemMonitor ? SystemMonitorWidgetSettings.valid(values)
            : windowWidget ? ActiveWindowWidgetSettings.valid(values) : media ? MediaWidgetSettings.valid(values)
            : bluetooth ? BluetoothWidgetSettings.valid(values) : AudioWidgetSettings.valid(values);
    }

    function showSetting(definition) {
        if (windowWidget) {
            if (vertical)
                return definition.key === "scope" || definition.key === "showTitle";
            if (definition.key === "layout")
                return draft.showTitle === true;
            if (definition.key === "stackAlignment" || definition.key === "emphasis")
                return draft.showTitle === true && draft.layout === "stacked";
            return true;
        }
        if (definition.key === "stackAlignment")
            return stackedReadout;
        if (systemMonitor && definition.key === "gpuDevice")
            return choosesGpu;
        if (systemMonitor && (definition.key === "storageDevice" || definition.key === "showDriveHealth"))
            return choosesStorage;
        if (systemMonitor && definition.key === "driveWarnings")
            return choosesStorage && draft.showDriveHealth === true;
        if (systemMonitor && definition.key === "driveTemperature")
            return choosesStorage && draft.showDriveHealth === true && draft.driveWarnings === true;
        if (systemMonitor && (definition.type === "boolean" || ["metrics", "refresh"].includes(definition.key)))
            return true;
        if (bluetooth || systemMonitor)
            return definition.key === "display" || draft.display !== "icon";
        const condition = definition.visibleWhen;
        return !condition || draft[condition.key] === condition.equals;
    }

    function displayDefinition(definition) {
        if (systemMonitor && definition.key === "gpuDevice")
            return Object.assign({}, definition, { type: "enum", options: gpuOptions() });
        if (systemMonitor && definition.key === "storageDevice")
            return Object.assign({}, definition, { type: "enum", options: storageOptions() });
        if (hidesMemory && definition.key === "display")
            return Object.assign({}, definition, { options: Array.from(definition.options).filter(option => option.value !== "usage") });
        if (windowWidget && vertical && definition.key === "showTitle")
            return Object.assign({}, definition, { description: qsTr("Side bars show the app icon. Include the window title when you hover over it.") });
        if (media && vertical && definition.key === "display")
            return Object.assign({}, definition, { description: qsTr("Side bars show only the icon or artwork. This choice applies to horizontal bars.") });
        if (definition.key === "unit" && draft.unit === "decibels")
            return Object.assign({}, definition, { description: qsTr("0 dB corresponds to 100% device gain. Devices without a decibel scale show a percentage.") });
        if (definition.key !== "order")
            return definition;
        const labels = stackedReadout
            ? { "icon-first": qsTr("Icon above value"), "value-first": qsTr("Value above icon") }
            : { "icon-first": qsTr("Icon first"), "value-first": qsTr("Value first") };
        return Object.assign({}, definition, { options: Array.from(definition.options,
            option => ({value: option.value, label: labels[option.value]})) });
    }

    contentItem: ColumnLayout {
        spacing: 12

        Loader {
            id: preview
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
            Layout.maximumWidth: root.vertical ? root.barHeight : Math.max(1, root.availableWidth)
            Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
            sourceComponent: root.systemMonitor ? systemMonitorSample
                : root.windowWidget ? activeWindowSample : root.media ? mediaSample
                : root.bluetooth ? bluetoothSample : audioSample
        }
        Component {
            id: systemMonitorSample
            BarSystemMonitorSample {
                objectName: "barSystemMonitorDraftPreview"
                settings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: activeWindowSample
            BarActiveWindowSample {
                objectName: "barActiveWindowDraftPreview"
                settings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: mediaSample
            BarMediaSample {
                objectName: "barMediaDraftPreview"
                displaySettings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: bluetoothSample
            BarBluetoothSample {
                objectName: "barBluetoothDraftPreview"
                displaySettings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: audioSample
            BarAudioSample {
                objectName: "barAudioDraftPreview"
                microphone: root.factory === "microphone"
                displaySettings: root.draft
                edge: root.barEdge
            }
        }

        ScrollView {
            id: scroll
            objectName: "bar" + root.widgetName + "WidgetScroll"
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
                    model: !root.visible ? [] : root.media || root.windowWidget
                        ? Array.from(root.definitions).filter(field => field.key !== "maxWidth") : root.definitions
                    delegate: SchemaSettingRow {
                        required property var modelData
                        Layout.fillWidth: true
                        definition: root.displayDefinition(modelData)
                        // Keep the memory unit preference when the bar omits memory.
                        settingValue: root.hidesMemory && settingKey === "display" && root.draft.display === "usage"
                            ? "percent" : root.draft[settingKey]
                        controlsEnabled: root.editable
                        visible: root.showSetting(definition)
                        onValueEdited: value => root.draft = Object.assign({}, root.draft, { [settingKey]: value })
                    }
                }
                Repeater {
                    model: root.visible && (root.media || root.windowWidget)
                        ? Array.from(root.definitions).filter(field => field.key === "maxWidth") : []
                    delegate: SettingsSpinBoxRow {
                        required property var modelData
                        Layout.fillWidth: true
                        visible: !root.vertical && root.draft.display !== "icon"
                        enabled: root.editable
                        controlObjectName: "bar" + root.widgetName + "MaxWidth"
                        title: modelData.label
                        description: modelData.description
                        from: modelData.minimum
                        to: modelData.maximum
                        stepSize: modelData.step ?? 1
                        editable: true
                        value: root.draft.maxWidth
                        onValueModified: value => root.draft = Object.assign({}, root.draft, {maxWidth: value})
                    }
                }
                ShellButton {
                    objectName: "bar" + root.widgetName + "Reset"
                    visible: root.media || root.windowWidget || root.systemMonitor
                    enabled: root.editable && !root.same(root.draft, root.defaults)
                    text: qsTr("Restore defaults")
                    onClicked: root.draft = Object.assign({}, root.defaults)
                }
            }
        }
        Label {
            Layout.fillWidth: true
            text: root.feedback
            visible: text.length > 0
            wrapMode: Text.Wrap
            textFormat: Text.PlainText
            color: ShellTheme.errorContainerForeground
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }
}
