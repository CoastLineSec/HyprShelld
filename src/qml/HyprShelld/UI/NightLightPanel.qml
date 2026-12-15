pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property NightLightButton trigger
    readonly property var provider: trigger?.provider
    readonly property bool writable: enabled && !!trigger?.writable
    readonly property bool scheduled: !!trigger?.nextChange
    readonly property bool overridden: !!trigger?.paused || !!trigger?.warm
    readonly property int temperature: provider?.nightLightTemperature ?? 4000
    signal dismissRequested()
    signal settingsRequested()

    objectName: "nightLightPanel"
    implicitWidth: 312
    implicitHeight: content.implicitHeight + 24
    clip: true
    focus: true
    Keys.onEscapePressed: dismissRequested()
    Keys.onBackPressed: dismissRequested()

    component Detail: Label {
        textFormat: Text.PlainText
        wrapMode: Text.Wrap
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        color: ShellTheme.onSurfaceMuted
    }

    ColumnLayout {
        id: content
        x: 12
        y: 12
        width: parent.width - 24
        spacing: 6

        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 2
                Detail {
                    Layout.fillWidth: true
                    text: qsTr("Night Light")
                    font.weight: Font.DemiBold
                    font.pixelSize: 16
                    color: ShellTheme.onSurface
                }
                Detail {
                    objectName: "nightLightState"
                    Layout.fillWidth: true
                    text: root.trigger?.statusText ?? ""
                }
            }
            ShellSwitch {
                id: toggle
                objectName: "nightLightToggle"
                Accessible.name: qsTr("Night Light")
                enabled: root.writable
                focus: enabled
                checked: root.trigger?.isOn ?? false
                onToggled: {
                    const next = checked;
                    checked = Qt.binding(() => root.trigger?.isOn ?? false);
                    if (enabled)
                        root.provider.setNightLightEnabled(next);
                }
            }
        }
        Detail {
            objectName: "nightLightApplied"
            Layout.fillWidth: true
            visible: !!root.trigger?.temperature
            text: root.provider?.nightLightCurrentBrightness > 0
                ? qsTr("%1 · Software brightness %2%").arg(root.trigger?.temperature ?? "").arg(root.provider.nightLightCurrentBrightness)
                : root.trigger?.temperature ?? ""
        }
        Detail {
            objectName: "nightLightNextChange"
            Layout.fillWidth: true
            visible: root.scheduled
            text: (root.overridden ? qsTr("Resumes %1") : qsTr("Next change · %1")).arg(root.trigger?.nextChange ?? "")
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.topMargin: 4
            Detail {
                Layout.fillWidth: true
                font.weight: Font.DemiBold
                text: root.provider?.nightLightAutomatic ? qsTr("Night temperature") : qsTr("Filter temperature")
                color: ShellTheme.onSurface
            }
            Detail {
                text: qsTr("%1 K").arg(slider.pressed ? slider.draft : root.temperature)
            }
        }
        ShellSlider {
            id: slider
            objectName: "nightLightSlider"
            Layout.fillWidth: true
            implicitHeight: 40
            from: 2500
            to: 6000
            stepSize: 100
            snapMode: Slider.SnapAlways
            enabled: root.writable && root.trigger.isOn
            Accessible.name: qsTr("Color temperature")
            Accessible.description: qsTr("Lower values are warmer.")
            property int draft: root.temperature
            property int initial: root.temperature

            Binding {
                target: slider
                property: "value"
                value: root.temperature
                when: !slider.pressed
                restoreMode: Binding.RestoreNone
            }
            function commit() {
                if (enabled && draft !== root.temperature)
                    root.provider.setNightLightTemperature(draft);
            }
            onMoved: {
                draft = Math.round(value / stepSize) * stepSize;
                if (!pressed)
                    commit();
            }
            onPressedChanged: {
                if (pressed) {
                    initial = root.temperature;
                    draft = initial;
                } else if (initial === root.temperature) {
                    commit();
                }
            }
        }
        RowLayout {
            Layout.fillWidth: true
            Detail { Layout.fillWidth: true; text: qsTr("Warmer") }
            Detail { text: qsTr("Cooler") }
        }
        RowLayout {
            Layout.fillWidth: true
            visible: root.scheduled && !root.overridden
            ShellButton {
                objectName: "nightLightWarm"
                Layout.fillWidth: true
                text: qsTr("Warm now")
                Accessible.description: qsTr("Use night settings until the next scheduled change")
                enabled: root.writable
                onClicked: if (enabled) root.provider.setNightLightOverride("warm")
            }
            ShellButton {
                objectName: "nightLightPause"
                Layout.fillWidth: true
                text: qsTr("Pause")
                Accessible.description: qsTr("Pause filtering and dimming until the next scheduled change")
                enabled: root.writable
                onClicked: if (enabled) root.provider.setNightLightOverride("pause")
            }
        }
        ShellButton {
            objectName: "nightLightResume"
            Layout.fillWidth: true
            visible: root.overridden
            enabled: root.writable
            text: qsTr("Resume schedule")
            onClicked: if (enabled) root.provider.setNightLightOverride("auto")
        }
        Detail {
            objectName: "nightLightError"
            Layout.fillWidth: true
            visible: text.length > 0
            color: ShellTheme.error
            text: root.provider?.lastErrorOperation === "night-light" ? root.provider.lastErrorMessage : ""
            maximumLineCount: 3
            elide: Text.ElideRight
            Accessible.role: Accessible.AlertMessage
        }
        ShellButton {
            objectName: "nightLightSettings"
            Layout.fillWidth: true
            focus: !toggle.enabled
            text: qsTr("Night Light settings")
            onClicked: if (enabled) root.settingsRequested()
        }
    }
}
