pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Frame {
    id: root

    required property var preferences
    required property var widgetOrder
    required property bool serviceAvailable
    required property bool supported
    required property bool busy
    required property string errorText
    readonly property var widgets: widgetOrder
        ? widgetOrder.start.concat(widgetOrder.center, widgetOrder.end).filter(row => row.factory === "system-tray")
        : []
    readonly property string unavailableText: {
        if (!serviceAvailable)
            return qsTr("Reconnect the configuration service to change the system tray.");
        if (!supported)
            return qsTr("Update the configuration service to change the system tray.");
        if (!widgets.some(row => row.available))
            return qsTr("The System Tray widget is unavailable. Check Components → Bar Widgets.");
        if (!widgets.some(row => row.enabled))
            return qsTr("Enable System Tray in Components → Bar Widgets to change these settings.");
        return "";
    }
    readonly property bool editable: !busy && unavailableText.length === 0
    readonly property var hidden: Array.from(preferences.hidden || [])
    readonly property var order: Array.from(preferences.order || [])
    readonly property bool organized: hidden.length > 0 || order.length > 0
    readonly property bool customized: organized || limit.savedValue !== limit.defaultValue
        || gap.savedValue !== gap.defaultValue || strength.savedValue !== strength.defaultValue
        || mode.savedValue !== mode.defaultValue || tint.savedValue !== tint.defaultValue
    // The preview uses sample apps. Never apply saved application identities to it.
    readonly property var previewPreferences: ({
        visibleLimit: limit.previewValue, iconSpacing: gap.previewValue,
        expansion: mode.savedValue, tint: tint.savedValue, tintStrength: strength.previewValue,
        order: [], hidden: []
    })
    signal appearanceRequested(int visibleLimit, int iconSpacing, string expansion, string tint, int tintStrength)
    signal organizationRequested(var order, var hidden, var expectedOrder, var expectedHidden)
    signal resetRequested()
    signal keyboardFocusRequested(Item control)

    function change(key: string, value: var) {
        if (!editable || preferences[key] === value)
            return;
        const next = Object.assign({}, preferences);
        next[key] = value;
        appearanceRequested(next.visibleLimit, next.iconSpacing, next.expansion, next.tint, next.tintStrength);
    }

    function restore(appId: string) {
        if (!editable || !hidden.includes(appId))
            return;
        organizationRequested(order, hidden.filter(id => id !== appId), order, hidden);
    }

    objectName: "systemTraySettings"
    padding: 22
    onPreferencesChanged: { if (confirmReset.visible) confirmReset.close(); }
    onEditableChanged: { if (!editable) confirmReset.close(); }

    background: Rectangle {
        color: root.palette.base
        radius: 16
        border.color: root.palette.mid
    }

    ShellDialog {
        id: confirmReset
        objectName: "trayResetDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        modal: true
        title: qsTr("Reset system tray?")
        width: Math.min(380, parent ? parent.width - 24 : 380)
        implicitHeight: 230
        height: Math.min(implicitHeight, parent ? parent.height - 24 : implicitHeight)
        closePolicy: Popup.CloseOnEscape
        contentItem: Label {
            text: qsTr("This clears the saved icon order and hidden apps and restores the default tray appearance. The tray stays in its current position.")
            wrapMode: Text.Wrap
        }
        footer: DialogButtonBox {
            ShellButton {
                text: qsTr("Cancel")
                DialogButtonBox.buttonRole: DialogButtonBox.RejectRole
            }
            ShellButton {
                objectName: "trayConfirmReset"
                text: qsTr("Reset")
                enabled: root.editable
                DialogButtonBox.buttonRole: DialogButtonBox.AcceptRole
            }
        }
        onAccepted: { if (root.editable) root.resetRequested(); }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 14

        Label {
            text: qsTr("System Tray")
            font.pixelSize: 18
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        Label {
            objectName: "trayHelp"
            Layout.fillWidth: true
            text: root.unavailableText || qsTr("Drag icons on the bar to reorder them. Hold the right mouse button on an icon to organize it. Automatic sizing shows up to 10 icons when space allows.")
            color: root.unavailableText ? ShellTheme.warning : ShellTheme.onSurfaceMuted
            wrapMode: Text.Wrap
            font.pixelSize: 13
        }
        Label {
            objectName: "trayError"
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.errorText
            textFormat: Text.PlainText
            color: ShellTheme.error
            wrapMode: Text.Wrap
            Accessible.role: Accessible.AlertMessage
        }

        GridLayout {
            Layout.fillWidth: true
            columns: width >= 620 ? 2 : 1
            columnSpacing: 24
            rowSpacing: 14
            uniformCellWidths: true

            FrameDimensionEditor {
                id: limit
                Layout.fillWidth: true
                title: qsTr("Visible icons")
                sliderName: "trayVisibleLimit"
                readoutName: "trayVisibleReadout"
                resetName: "resetTrayVisibleLimit"
                resetLabel: qsTr("Reset visible icon limit")
                unavailableText: ""
                editable: root.editable
                minimumValue: 0
                maximumValue: 20
                defaultValue: 0
                savedValue: root.preferences.visibleLimit ?? defaultValue
                formatValue: value => value === 0 ? qsTr("Auto") : String(value)
                onValueRequested: value => root.change("visibleLimit", value)
                onResetRequested: root.change("visibleLimit", defaultValue)
                onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
            }
            FrameDimensionEditor {
                id: gap
                Layout.fillWidth: true
                title: qsTr("Icon spacing")
                sliderName: "trayIconSpacing"
                resetName: "resetTrayIconSpacing"
                resetLabel: qsTr("Reset tray icon spacing")
                unavailableText: ""
                editable: root.editable
                minimumValue: 0
                maximumValue: 20
                defaultValue: 8
                savedValue: root.preferences.iconSpacing ?? defaultValue
                onValueRequested: value => root.change("iconSpacing", value)
                onResetRequested: root.change("iconSpacing", defaultValue)
                onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
            }
            PlacementChoice {
                id: mode
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                title: qsTr("Show extra icons")
                pickerName: "trayExpansion"
                resetName: "resetTrayExpansion"
                resetLabel: qsTr("Reset tray expansion")
                choices: ["popup", "inline"]
                labels: ({"popup": qsTr("In a popout"), "inline": qsTr("On the bar")})
                defaultValue: "popup"
                savedValue: root.preferences.expansion || defaultValue
                writable: root.editable
                onValueRequested: value => root.change("expansion", value)
                onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
            }
            PlacementChoice {
                id: tint
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                title: qsTr("Icon color")
                pickerName: "trayTint"
                resetName: "resetTrayTint"
                resetLabel: qsTr("Reset tray icon color")
                choices: ["none", "monochrome", "primary", "secondary"]
                labels: ({"none": qsTr("Original"), "monochrome": qsTr("Monochrome"),
                    "primary": qsTr("Primary"), "secondary": qsTr("Secondary")})
                defaultValue: "none"
                savedValue: root.preferences.tint || defaultValue
                writable: root.editable
                onValueRequested: value => root.change("tint", value)
                onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
            }
        }

        FrameDimensionEditor {
            id: strength
            Layout.fillWidth: true
            visible: tint.savedValue === "primary" || tint.savedValue === "secondary"
            title: qsTr("Tint strength")
            sliderName: "trayTintStrength"
            readoutName: "trayTintReadout"
            resetName: "resetTrayTintStrength"
            resetLabel: qsTr("Reset tray tint strength")
            unavailableText: ""
            editable: root.editable
            minimumValue: 0
            maximumValue: 100
            defaultValue: 70
            savedValue: root.preferences.tintStrength ?? defaultValue
            formatValue: value => qsTr("%1%").arg(value)
            onValueRequested: value => root.change("tintStrength", value)
            onResetRequested: root.change("tintStrength", defaultValue)
            onKeyboardFocusRequested: control => root.keyboardFocusRequested(control)
        }
        Label {
            Layout.fillWidth: true
            visible: root.hidden.length > 0
            text: qsTr("Hidden apps")
            color: ShellTheme.onSurface
            font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        ListView {
            id: hiddenApps
            objectName: "trayHiddenApps"
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(4, count) * 48
            visible: count > 0
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.hidden
            ScrollBar.vertical: ScrollBar {}
            delegate: RowLayout {
                id: row
                required property string modelData
                required property int index
                width: hiddenApps.width - (hiddenApps.count > 4 ? 14 : 0)
                height: 48
                spacing: 8
                Label {
                    objectName: "trayHiddenId-" + row.index
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    text: row.modelData
                    textFormat: Text.PlainText
                    color: ShellTheme.onSurface
                    elide: Text.ElideMiddle
                }
                ShellButton {
                    id: restore
                    objectName: "trayRestore-" + row.index
                    implicitHeight: 44
                    enabled: root.editable
                    text: qsTr("Restore")
                    Accessible.name: qsTr("Restore %1 to the tray").arg(row.modelData)
                    onClicked: root.restore(row.modelData)
                    onVisualFocusChanged: {
                        if (visualFocus) {
                            hiddenApps.positionViewAtIndex(row.index, ListView.Contain);
                            root.keyboardFocusRequested(restore);
                        }
                    }
                }
            }
        }
        ShellButton {
            id: reset
            objectName: "trayReset"
            Layout.alignment: Qt.AlignRight
            implicitHeight: 44
            text: qsTr("Reset system tray")
            enabled: root.editable && root.customized
            onVisualFocusChanged: { if (visualFocus) root.keyboardFocusRequested(reset); }
            onClicked: {
                if (root.organized)
                    confirmReset.open();
                else
                    root.resetRequested();
            }
        }
    }
}
