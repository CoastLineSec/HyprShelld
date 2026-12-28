pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    property var desktop: null
    property string kind: "other"
    property string selector: ""
    property bool deviceEnabled: true
    property int overrideCount: 0
    property var overrides: ({})
    readonly property string mappingSummary: {
        const parts = [];
        if (Object.prototype.hasOwnProperty.call(root.overrides, "output"))
            parts.push(qsTr("Display · %1").arg(root.overrides.output || qsTr("All displays")));
        if (root.overrides.tags)
            parts.push(qsTr("Tags · %1").arg(root.overrides.tags));
        if (root.overrides.scroll_points)
            parts.push(qsTr("Scroll speeds · %1").arg(String(root.overrides.scroll_points).split(" ").slice(1).join(" → ")));
        return parts.join("\n");
    }
    readonly property string overrideSummary: root.overrideCount === 1
        ? qsTr("1 override") : qsTr("%1 overrides").arg(root.overrideCount)
    property bool compact: width < 560

    font.family: root.desktop?.fontFamily || ShellTheme.fontFamily
    readonly property color ink: tone("onSurface")
    readonly property color mutedInk: ControlMetrics.highContrast ? ink : tone("onSurfaceMuted")
    readonly property color detailInk: ControlMetrics.highContrast ? ink : tone("accentText")
    readonly property color accent: ControlMetrics.highContrast ? ink : tone("primary")
    readonly property color highlight: ControlMetrics.highContrast ? ink : tone("companion")
    readonly property color edge: ControlMetrics.highContrast ? ink : tone("outlineStrong")
    readonly property color chassis: tone("primaryContainer")
    readonly property color inset: tone("surfaceContainerHigh")

    function tone(role: string): color {
        return desktop?.colorFor(ShellTheme.effectiveMode, role) ?? ShellTheme.colorFor(ShellTheme.effectiveMode, role);
    }

    function kindLabel() {
        const labels = {
            keyboard: qsTr("Keyboard"),
            pointer: qsTr("Pointing device"),
            touchpad: qsTr("Touchpad"),
            touch: qsTr("Touch device"),
            tablet: qsTr("Drawing tablet"),
            tabletTool: qsTr("Tablet tool"),
            switch: qsTr("Switch"),
            other: qsTr("Other input device")
        };
        return labels[root.kind] || labels.other;
    }

    objectName: "inputDeviceVisualPreview"
    Layout.fillWidth: true
    padding: root.compact ? 14 : 18
    Accessible.name: qsTr("%1 preview for %2. %3 with %4.").arg(root.kindLabel())
        .arg(root.selector.length > 0 ? root.selector : qsTr("unnamed device"))
        .arg(root.deviceEnabled ? qsTr("Enabled") : qsTr("Disabled")).arg(root.overrideSummary)

    background: Rectangle {
        color: root.tone("card")
        radius: 18
        border.color: root.deviceEnabled ? root.accent : root.edge
    }

    RowLayout {
        anchors.fill: parent
        spacing: root.compact ? 14 : 22

        Item {
            id: stage

            Layout.preferredWidth: root.compact ? 154 : 210
            Layout.preferredHeight: root.compact ? 128 : 154

            Rectangle {
                anchors.fill: parent
                radius: 16
                color: root.tone("well")
                border.color: root.edge
            }

            Item {
                id: glyph

                anchors.centerIn: parent
                width: stage.width - 34
                height: stage.height - 34
                opacity: root.deviceEnabled || ControlMetrics.highContrast ? 1 : 0.45

                Rectangle {
                    id: keyboardBody

                    visible: root.kind === "keyboard"
                    anchors.centerIn: parent
                    width: glyph.width
                    height: Math.min(glyph.height, width * 0.54)
                    radius: 10
                    color: root.chassis
                    border.color: root.accent

                    Grid {
                        anchors.fill: parent
                        anchors.margins: 10
                        columns: 5
                        spacing: 5

                        Repeater {
                            model: 15

                            Rectangle {
                                required property int index

                                width: (keyboardBody.width - 40) / 5
                                height: (keyboardBody.height - 30) / 3
                                radius: 3
                                color: index === 12 ? root.accent : root.inset
                                border.color: root.edge
                            }
                        }
                    }
                }

                Rectangle {
                    id: pointerBody

                    visible: root.kind === "pointer"
                    anchors.centerIn: parent
                    width: Math.min(78, glyph.width * 0.48)
                    height: Math.min(112, glyph.height)
                    radius: width / 2
                    color: root.chassis
                    border.color: root.accent

                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: 9
                        width: 4
                        height: 24
                        radius: 2
                        color: root.highlight
                    }

                    Rectangle {
                        x: parent.width / 2 - 1
                        y: 0
                        width: 2
                        height: parent.height * 0.44
                        color: root.edge
                    }

                    Rectangle {
                        x: 5
                        y: parent.height * 0.44
                        width: parent.width - 10
                        height: 2
                        color: root.edge
                    }
                }

                Rectangle {
                    id: touchpadBody

                    visible: root.kind === "touchpad"
                    anchors.centerIn: parent
                    width: glyph.width * 0.9
                    height: glyph.height * 0.72
                    radius: 12
                    color: root.chassis
                    border.color: root.accent

                    Rectangle {
                        anchors.left: parent.left
                        anchors.right: parent.right
                        anchors.bottom: parent.bottom
                        anchors.margins: 7
                        height: 22
                        radius: 6
                        color: root.inset
                        border.color: root.edge

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: 1
                            height: parent.height
                            color: root.edge
                        }
                    }

                    Rectangle {
                        x: parent.width * 0.62
                        y: parent.height * 0.24
                        width: 13
                        height: 13
                        radius: 7
                        color: root.highlight
                    }
                }

                Rectangle {
                    id: tabletBody

                    visible: ["touch", "tablet", "tabletTool"].includes(root.kind)
                    anchors.centerIn: parent
                    width: glyph.width * 0.9
                    height: glyph.height * 0.78
                    radius: 9
                    color: root.chassis
                    border.width: 2
                    border.color: root.accent

                    Rectangle {
                        anchors.fill: parent
                        anchors.margins: 11
                        radius: 5
                        color: root.tone("well")
                        border.color: root.edge

                        Rectangle {
                            x: parent.width * 0.18
                            y: parent.height * 0.62
                            width: parent.width * 0.55
                            height: 4
                            rotation: -24
                            radius: 2
                            color: root.accent
                        }

                        Rectangle {
                            x: parent.width * 0.65
                            y: parent.height * 0.24
                            width: 15
                            height: 15
                            radius: 8
                            color: root.highlight
                        }
                    }
                }

                Rectangle {
                    id: genericBody

                    visible: !["keyboard", "pointer", "touchpad", "touch", "tablet", "tabletTool"].includes(root.kind)
                    anchors.centerIn: parent
                    width: Math.min(glyph.width * 0.78, 124)
                    height: Math.min(glyph.height * 0.78, 104)
                    radius: 14
                    color: root.chassis
                    border.color: root.accent

                    Rectangle {
                        anchors.centerIn: parent
                        width: parent.width * 0.48
                        height: parent.height * 0.48
                        radius: 10
                        color: root.inset
                        border.color: root.accent
                    }

                    Repeater {
                        model: 4

                        Rectangle {
                            required property int index

                            x: index < 2 ? 10 : genericBody.width - 18
                            y: index % 2 === 0 ? 18 : genericBody.height - 26
                            width: 8
                            height: 8
                            radius: 4
                            color: root.highlight
                        }
                    }
                }

                Rectangle {
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    width: 18
                    height: 18
                    radius: 9
                    color: root.deviceEnabled ? root.tone("success") : root.tone("onSurfaceDisabled")
                    border.color: root.tone("card")
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            spacing: 7

            Label {
                Layout.fillWidth: true
                text: qsTr("%1 preview").arg(root.kindLabel())
                color: root.ink
                font.pixelSize: root.compact ? 18 : 22
                font.weight: Font.DemiBold
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                Accessible.role: Accessible.Heading
                Accessible.name: text
            }

            Label {
                Layout.fillWidth: true
                text: root.selector.length > 0 ? root.selector : qsTr("No Hyprland selector yet")
                color: root.detailInk
                font.pixelSize: 12
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
            }

            Label {
                Layout.fillWidth: true
                text: root.deviceEnabled
                    ? qsTr("Applying these settings enables this device in the managed Lua configuration.")
                    : qsTr("Applying these settings keeps this device in the list with enabled = false.")
                color: root.mutedInk
                font.pixelSize: 12
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
            }

            Label {
                Layout.fillWidth: true
                visible: root.mappingSummary.length > 0
                text: root.mappingSummary
                color: root.detailInk
                font.pixelSize: 12
                wrapMode: Text.WrapAnywhere
                textFormat: Text.PlainText
                Accessible.name: text
            }

            RowLayout {
                spacing: 8

                Label {
                    text: root.deviceEnabled ? qsTr("ENABLED") : qsTr("DISABLED")
                    color: root.deviceEnabled ? root.ink : root.mutedInk
                    font.pixelSize: 11
                    font.weight: Font.Bold
                    textFormat: Text.PlainText
                }

                Rectangle {
                    Layout.preferredWidth: 4
                    Layout.preferredHeight: 4
                    radius: 2
                    color: root.edge
                }

                Label {
                    text: root.overrideSummary
                    color: root.mutedInk
                    font.pixelSize: 11
                    font.weight: Font.DemiBold
                    textFormat: Text.PlainText
                }
            }
        }
    }
}
