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
    readonly property bool keepAwake: factory === "keep-awake"
    readonly property bool nightLight: factory === "night-light"
    readonly property bool scratchPad: factory === "scratch-pad"
    readonly property bool weather: factory === "weather"
    readonly property bool keyboardLayout: factory === "keyboard-layout"
    readonly property bool systemMonitor: factory === "system-monitor"
    readonly property bool miniGraphs: systemMonitor && ["graph", "graph-percent"].includes(draft.display)
    readonly property bool choosesGpu: systemMonitor && (draft.showGpu === true || ["gpu", "all"].includes(draft.metrics))
    readonly property bool hidesMemory: systemMonitor && ["cpu", "gpu"].includes(draft.metrics)
    readonly property bool choosesStorage: systemMonitor && draft.showStorage === true
    readonly property bool choosesSensors: systemMonitor && draft.showSensors === true
    property var sensorDevices: []
    property var gpuDevices: []
    property var storageDevices: []
    property var connectedInputDevices: null
    property bool checkingKeyboards: false
    property bool canRefreshKeyboards: false
    signal refreshKeyboardsRequested()
    readonly property string widgetName: systemMonitor ? "SystemMonitor" : windowWidget ? "ActiveWindow"
        : keepAwake ? "KeepAwake" : nightLight ? "NightLight"
        : scratchPad ? "ScratchPad"
        : weather ? "Weather"
        : keyboardLayout ? "KeyboardLayout" : media ? "Media" : bluetooth ? "Bluetooth" : "Audio"
    readonly property var defaults: systemMonitor ? SystemMonitorWidgetSettings.defaults
        : keepAwake ? KeepAwakeWidgetSettings.defaults
        : nightLight ? NightLightWidgetSettings.defaults
        : scratchPad ? ScratchPadWidgetSettings.defaults
        : weather ? WeatherWidgetSettings.defaults
        : keyboardLayout ? KeyboardLayoutWidgetSettings.defaults
        : windowWidget ? ActiveWindowWidgetSettings.defaults : media ? MediaWidgetSettings.defaults
        : bluetooth ? BluetoothWidgetSettings.defaults : AudioWidgetSettings.defaults
    readonly property bool stackedReadout: systemMonitor ? (preview.item as SystemMonitorButton)?.stackedReadout ?? false
        : weather ? (preview.item as WeatherButton)?.stackedReadout ?? false
        : bluetooth ? (preview.item as BluetoothButton)?.stackedReadout ?? false
        : (preview.item as AudioButton)?.stackedReadout ?? false

    objectName: "bar" + widgetName + "WidgetDialog"
    title: systemMonitor ? qsTr("System Monitor widget")
        : keepAwake ? qsTr("Keep Awake widget")
        : nightLight ? qsTr("Night Light widget")
        : scratchPad ? qsTr("Scratch Pad widget")
        : weather ? qsTr("Weather widget")
        : keyboardLayout ? qsTr("Keyboard Layout widget")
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
    onAboutToShow: if (keyboardLayout && canRefreshKeyboards) refreshKeyboardsRequested()

    SystemMonitorClient {
        id: hardware
        monitorSensors: root.visible && root.choosesSensors
        monitorGpus: root.visible && root.choosesGpu
        monitorDrives: root.visible && root.choosesStorage
        active: monitorGpus || monitorDrives || monitorSensors
        onReadingChanged: {
            // Keep the open picker stable while usage samples change.
            const channels = Array.from(reading.sensors?.channels ?? []).filter(channel => channel.stable);
            if (channels.length !== root.sensorDevices.length || root.sensorDevices.some((sensor, index) =>
                    sensor.id !== channels[index].id || sensor.label !== channels[index].label
                    || sensor.chip !== channels[index].chip || sensor.kind !== channels[index].kind))
                root.sensorDevices = channels.map(channel => ({
                    id: channel.id, label: channel.label, chip: channel.chip, kind: channel.kind
                }));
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

    readonly property bool weatherSettingsOpen: visible && weather
    property var weatherPlaces: weatherSettingsOpen ? WeatherClient.state.places ?? [] : []
    onWeatherSettingsOpenChanged: {
        if (weatherSettingsOpen)
            WeatherClient.subscribe();
        else
            WeatherClient.unsubscribe();
    }
    Component.onDestruction: if (weatherSettingsOpen) WeatherClient.unsubscribe()

    function weatherOptions() {
        const options = [{ value: "", label: qsTr("Follow Weather") }];
        for (const place of weatherPlaces)
            options.push({ value: place.id, label: place.label || place.name });
        if (draft.placeId && !options.some(option => option.value === draft.placeId))
            options.push({ value: draft.placeId, label: qsTr("Saved place unavailable") });
        return options;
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
            : keepAwake ? KeepAwakeWidgetSettings.valid(values)
            : nightLight ? NightLightWidgetSettings.valid(values)
            : scratchPad ? ScratchPadWidgetSettings.valid(values)
            : weather ? WeatherWidgetSettings.valid(values)
            : keyboardLayout ? KeyboardLayoutWidgetSettings.valid(values)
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
        if (systemMonitor && ["graphWidth", "graphHistory"].includes(definition.key))
            return miniGraphs;
        if (miniGraphs && ["layout", "order", "stackAlignment", "emphasis"].includes(definition.key)) {
            if (draft.display === "graph" || (vertical && definition.key === "layout"))
                return false;
        }
        if (definition.key === "stackAlignment")
            return stackedReadout;
        if (systemMonitor && ["showTemperature", "showFrequency", "showCores"].includes(definition.key))
            return draft.showCpu === true;
        if (systemMonitor && definition.key === "showMemoryDetails")
            return draft.showMemory === true;
        if (systemMonitor && definition.key === "gpuDevice")
            return choosesGpu;
        if (systemMonitor && (definition.key === "applicationSort" || definition.key === "applicationLimit"))
            return draft.showApplications === true;
        if (systemMonitor && (definition.key === "sensorTemperature" || definition.key === "sensorFanMinimum"))
            return choosesSensors;
        if (systemMonitor && (definition.key === "storageDevice" || definition.key === "showDriveHealth"))
            return choosesStorage;
        if (systemMonitor && definition.key === "driveWarnings")
            return choosesStorage && draft.showDriveHealth === true;
        if (systemMonitor && definition.key === "driveTemperature")
            return choosesStorage && draft.showDriveHealth === true && draft.driveWarnings === true;
        if (systemMonitor && (definition.type === "boolean" || ["metrics", "refresh"].includes(definition.key)))
            return true;
        if (weather && definition.key === "placeId")
            return true;
        if (bluetooth || weather || systemMonitor)
            return definition.key === "display" || draft.display !== "icon";
        const condition = definition.visibleWhen;
        return !condition || draft[condition.key] === condition.equals;
    }

    function displayDefinition(definition) {
        if (weather && definition.key === "placeId")
            return Object.assign({}, definition, { type: "enum", options: weatherOptions() });
        if (systemMonitor && definition.key === "gpuDevice")
            return Object.assign({}, definition, { type: "enum", options: gpuOptions() });
        if (systemMonitor && definition.key === "storageDevice")
            return Object.assign({}, definition, { type: "enum", options: storageOptions() });
        if (hidesMemory && definition.key === "display")
            return Object.assign({}, definition, { options: Array.from(definition.options).filter(option => option.value !== "usage") });
        if (keepAwake && vertical && definition.key === "display")
            return Object.assign({}, definition, { description: qsTr("Side bars show the remaining time below the icon.") });
        if (nightLight && vertical && definition.key === "display")
            return Object.assign({}, definition, { description: qsTr("Side bars show the temperature below the icon.") });
        if (keyboardLayout && vertical && definition.key === "display")
            return Object.assign({}, definition, { description: qsTr("Side bars shorten full layout names to codes and stack the icon above the code.") });
        if (windowWidget && vertical && definition.key === "showTitle")
            return Object.assign({}, definition, { description: qsTr("Side bars show the app icon. Include the window title when you hover over it.") });
        if (media && vertical && definition.key === "display")
            return Object.assign({}, definition, { description: qsTr("Side bars show only the icon or artwork. This choice applies to horizontal bars.") });
        if (definition.key === "unit" && draft.unit === "decibels")
            return Object.assign({}, definition, { description: qsTr("0 dB corresponds to 100% device gain. Devices without a decibel scale show a percentage.") });
        if (miniGraphs && definition.key === "layout")
            return Object.assign({}, definition, { description: qsTr("Arrange each graph and percentage side by side or on separate lines.") });
        if (miniGraphs && definition.key === "emphasis")
            return Object.assign({}, definition, {
                description: qsTr("Choose the relative sizes of the graph and percentage."),
                options: Array.from(definition.options, option => option.value === "icon"
                    ? { value: "icon", label: qsTr("Larger graph") } : option)
            });
        if (definition.key !== "order")
            return definition;
        const labels = stackedReadout
            ? { "icon-first": miniGraphs ? qsTr("Graph above value") : qsTr("Icon above value"),
                "value-first": miniGraphs ? qsTr("Value above graph") : qsTr("Value above icon") }
            : { "icon-first": miniGraphs ? qsTr("Graph first") : qsTr("Icon first"), "value-first": qsTr("Value first") };
        return Object.assign({}, definition, { options: Array.from(definition.options,
            option => ({value: option.value, label: labels[option.value]})) });
    }

    contentItem: ColumnLayout {
        spacing: 12

        Label {
            objectName: root.keepAwake ? "barKeepAwakePreviewCaption"
                : root.scratchPad ? "barScratchPadPreviewCaption"
                : root.weather ? "barWeatherPreviewCaption"
                : root.nightLight ? "barNightLightPreviewCaption"
                : root.keyboardLayout ? "barKeyboardPreviewCaption" : "barDevicePreviewCaption"
            Layout.alignment: Qt.AlignHCenter
            Layout.maximumWidth: root.availableWidth
            text: root.keepAwake ? qsTr("Example with Keep Awake on")
                : root.scratchPad ? qsTr("Example with a note in the Scratch Pad")
                : root.weather ? qsTr("Sample forecast · Change units in Weather")
                : root.nightLight ? qsTr("Example at 4000 K")
                : root.keyboardLayout ? qsTr("Example using the US layout")
                : qsTr("Preview with sample activity")
            wrapMode: Text.Wrap
            font.pixelSize: 12
            color: root.palette.placeholderText
        }

        Loader {
            id: preview
            Layout.alignment: Qt.AlignHCenter
            Layout.preferredWidth: root.vertical ? root.barHeight : implicitWidth
            Layout.maximumWidth: root.vertical ? root.barHeight : Math.max(1, root.availableWidth)
            Layout.preferredHeight: root.vertical ? implicitHeight : root.barHeight
            Layout.maximumHeight: root.vertical && root.miniGraphs ? 240 : Number.POSITIVE_INFINITY
            sourceComponent: root.systemMonitor ? systemMonitorSample
                : root.keepAwake ? keepAwakeSample
                : root.nightLight ? nightLightSample
                : root.scratchPad ? scratchPadSample
                : root.weather ? weatherSample
                : root.keyboardLayout ? keyboardLayoutSample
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
            id: keyboardLayoutSample
            BarKeyboardLayoutSample {
                objectName: "barKeyboardLayoutDraftPreview"
                settings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: keepAwakeSample
            BarKeepAwakeSample {
                objectName: "barKeepAwakeDraftPreview"
                settings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: nightLightSample
            BarNightLightSample {
                objectName: "barNightLightDraftPreview"
                settings: root.draft
                edge: root.barEdge
            }
        }
        Component {
            id: weatherSample
            WeatherButton {
                objectName: "barWeatherDraftPreview"
                enabled: false
                edge: root.barEdge
                displaySettings: Object.assign({}, WeatherWidgetSettings.defaults, root.draft)
                forecast: WeatherFormat.sample
            }
        }
        Component {
            id: scratchPadSample
            ScratchPadButton {
                objectName: "barScratchPadDraftPreview"
                enabled: false
                edge: root.barEdge
                displaySettings: Object.assign({}, ScratchPadWidgetSettings.defaults, root.draft)
                hasText: true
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

        SettingsScrollView {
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

                ColumnLayout {
                    id: keyboard
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.visible && root.keyboardLayout
                    readonly property string selected: visible ? root.draft.keyboard ?? "" : ""
                    readonly property var devices: visible && root.connectedInputDevices && !root.checkingKeyboards
                        ? Array.from(root.connectedInputDevices).filter(row => row.observedKind === "keyboard"
                            && !!row.sessionSelector && KeyboardLayoutWidgetSettings.validKeyboard(row.sessionSelector))
                        : []
                    readonly property var current: devices.find(row => row.sessionSelector === selected)
                    readonly property var options: {
                        const choices = [{value: "", label: qsTr("Follow main keyboard")}];
                        for (const row of devices)
                            choices.push({value: row.sessionSelector, label: row.sessionSelector});
                        if (selected && !current)
                            choices.push({value: selected, label: selected});
                        return choices;
                    }

                    Label {
                        text: qsTr("Keyboard")
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        color: root.palette.text
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ShellComboBox {
                            objectName: "barKeyboardPicker"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            implicitHeight: 42
                            Accessible.name: qsTr("Keyboard")
                            enabled: root.editable && !root.checkingKeyboards
                            model: keyboard.options
                            textRole: "label"
                            valueRole: "value"
                            currentIndex: keyboard.options.findIndex(choice => choice.value === keyboard.selected)
                            onModelChanged: if (popup?.visible) popup.close()
                            onActivated: index => {
                                const choice = keyboard.options[index];
                                if (enabled && choice)
                                    root.draft = Object.assign({}, root.draft, {keyboard: choice.value});
                            }
                        }
                        ShellButton {
                            objectName: "barKeyboardRefresh"
                            text: qsTr("Refresh")
                            icon.name: "view-refresh-symbolic"
                            implicitHeight: 42
                            enabled: root.canRefreshKeyboards
                            onClicked: root.refreshKeyboardsRequested()
                        }
                    }
                    Label {
                        objectName: "barKeyboardStatus"
                        Layout.fillWidth: true
                        text: {
                            if (root.checkingKeyboards)
                                return qsTr("Checking keyboards…");
                            if (!root.connectedInputDevices)
                                return qsTr("Connection status unavailable. Your keyboard selection is preserved.");
                            if (keyboard.selected && !keyboard.current)
                                return qsTr("Offline. This widget will wait for that keyboard. Choose another keyboard to reassign it.");
                            if (keyboard.current?.activeKeymap)
                                return qsTr("Last reported layout · %1").arg(keyboard.current.activeKeymap);
                            if (!keyboard.devices.length)
                                return qsTr("No keyboards available for individual selection. Connect a keyboard and refresh.");
                            return qsTr("This widget shows the layout and lock indicators for the selected keyboard.");
                        }
                        wrapMode: Text.Wrap
                        textFormat: Text.PlainText
                        font.pixelSize: 12
                        color: root.palette.placeholderText
                    }
                }

                Loader {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    active: root.visible && root.systemMonitor
                    visible: active
                    sourceComponent: MonitorSectionEditor {
                        settings: root.draft
                        viewport: scroll.contentItem as Flickable
                        enabled: root.editable
                        onEdited: (key, value) => root.draft = Object.assign({}, root.draft, { [key]: value })
                    }
                }
                Repeater {
                    model: !root.visible ? [] : root.media || root.windowWidget
                        ? Array.from(root.definitions).filter(field => field.key !== "maxWidth")
                        : root.keyboardLayout ? Array.from(root.definitions).filter(field => field.key !== "keyboard")
                        : root.systemMonitor ? Array.from(root.definitions).filter(field =>
                            !["sensorOverrides", "sectionOrder", "expandedSections", "showCpu", "showMemory",
                                "showStorage", "showSensors", "showGpu", "showVirtualMachines", "showApplications"].includes(field.key))
                        : root.definitions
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
                ColumnLayout {
                    id: sensors
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    visible: root.visible && root.choosesSensors
                    enabled: root.editable
                    spacing: 6
                    property string chosen: ""
                    readonly property var overrides: {
                        try {
                            return JSON.parse(root.draft.sensorOverrides ?? "{}") ?? {};
                        } catch (error) {
                            return {};
                        }
                    }
                    readonly property var options: {
                        const items = root.sensorDevices.map(sensor =>
                            ({ id: sensor.id, label: sensor.label + " · " + sensor.chip }));
                        // Keep the edited channel selected through unplugging, even before it has a saved name.
                        const ids = Object.keys(overrides);
                        if (chosen && !ids.includes(chosen))
                            ids.push(chosen);
                        for (const id of ids) {
                            if (!items.some(item => item.id === id))
                                items.push({ id, label: qsTr("%1 (unavailable)").arg(overrides[id]?.name || id.slice(0, 8)) });
                        }
                        return items;
                    }
                    readonly property string selected: chosen || options[0]?.id || ""
                    readonly property var current: overrides[selected] ?? {}
                    readonly property string customName: current.name ?? ""
                    readonly property string status: hardware.reading.sensors?.status ?? ""
                    onVisibleChanged: if (!visible) chosen = ""

                    function update(values) {
                        if (!selected)
                            return;
                        chosen = selected;
                        const next = Object.assign({}, overrides);
                        const entry = Object.assign({}, values);
                        for (const key of Object.keys(entry)) {
                            if (!entry[key])
                                delete entry[key];
                        }
                        if (Object.keys(entry).length)
                            next[selected] = entry;
                        else
                            delete next[selected];
                        root.draft = Object.assign({}, root.draft, { sensorOverrides: JSON.stringify(next) });
                    }

                    Label {
                        Layout.fillWidth: true
                        text: qsTr("Individual sensors")
                        textFormat: Text.PlainText
                        color: root.palette.text
                        font.pixelSize: 14
                        font.weight: Font.Medium
                        Accessible.role: Accessible.Heading
                    }
                    Label {
                        Layout.fillWidth: true
                        visible: !root.sensorDevices.length
                        text: sensors.status === "unsupported" ? qsTr("Update hyprhwmon to view hardware sensors.")
                            : sensors.status === "waiting" ? qsTr("Looking for hardware sensors…")
                            : qsTr("No configurable sensors available.")
                        textFormat: Text.PlainText
                        color: root.palette.placeholderText
                        wrapMode: Text.Wrap
                    }
                    ShellComboBox {
                        objectName: "barSensorPicker"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!sensors.selected
                        Accessible.name: qsTr("Sensor")
                        model: sensors.options
                        textRole: "label"
                        valueRole: "id"
                        currentIndex: sensors.options.findIndex(item => item.id === sensors.selected)
                        onActivated: index => sensors.chosen = sensors.options[index].id
                    }
                    ShellTextField {
                        objectName: "barSensorName"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        visible: !!sensors.selected
                        placeholderText: qsTr("Display name")
                        Accessible.name: placeholderText
                        maximumLength: 48
                        text: sensors.customName
                        selectByMouse: true
                        onActiveFocusChanged: if (activeFocus) sensors.chosen = sensors.selected
                        onTextEdited: sensors.update(Object.assign({}, sensors.current, { name: text.trim().normalize("NFC") }))
                    }
                    SettingsToggleRow {
                        Layout.fillWidth: true
                        visible: !!sensors.selected
                        title: qsTr("Show in panel")
                        controlObjectName: "barSensorShown"
                        checked: !sensors.current.hidden
                        onValueModified: value => sensors.update(Object.assign({}, sensors.current, { hidden: !value }))
                    }
                    SettingsToggleRow {
                        Layout.fillWidth: true
                        visible: !!sensors.selected
                        title: qsTr("Sensor warnings")
                        description: qsTr("Use the warning thresholds above for this sensor.")
                        controlObjectName: "barSensorWarnings"
                        checked: !sensors.current.muted
                        onValueModified: value => sensors.update(Object.assign({}, sensors.current, { muted: !value }))
                    }
                    ShellButton {
                        objectName: "barSensorReset"
                        visible: !!sensors.selected
                        text: qsTr("Reset sensor")
                        enabled: !!sensors.overrides[sensors.selected]
                        onClicked: sensors.update({})
                    }
                }
                Label {
                    Layout.fillWidth: true
                    visible: root.systemMonitor && !root.validDraft && !!root.draft.sensorOverrides
                        && !root.valid(Object.assign({}, root.defaults, {sensorOverrides: root.draft.sensorOverrides}))
                    text: (root.draft.sensorOverrides?.length ?? 0) > 4096
                        ? qsTr("Too many custom sensor settings. Reset a sensor or shorten a name.")
                        : qsTr("Use a plain sensor name without control characters or angle brackets.")
                    textFormat: Text.PlainText
                    color: ShellTheme.errorContainerForeground
                    wrapMode: Text.Wrap
                    Accessible.role: Accessible.AlertMessage
                }
                ShellButton {
                    objectName: "bar" + root.widgetName + "Reset"
                    visible: root.media || root.windowWidget || root.keyboardLayout || root.nightLight
                        || root.keepAwake || root.scratchPad || root.weather || root.systemMonitor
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
