pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root
    required property var calculator
    property bool lifecycleBlocked: false
    readonly property bool unsavedChanges: false

    title: qsTr("Calculator")
    flags: Qt.Window | Qt.FramelessWindowHint
    minimumWidth: 352
    minimumHeight: 522
    width: Math.max(minimumWidth, Math.min(386, Screen.desktopAvailableWidth - 64))
    height: Math.max(minimumHeight, Math.min(576, Screen.desktopAvailableHeight - 64))
    visible: true
    color: ShellTheme.sidebar
    palette: ShellPalette {}
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    enum Mode { Standard, Scientific, Convert, Programmer }
    property int mode: Main.Standard
    property bool expanded: false

    function useNumber(number) {
        calculator.expression = number;
        openMode(Main.Standard);
        standard.finishRestore();
    }

    function focusPage() {
        if (mode === Main.Programmer)
            programmer.edit();
        else if (mode === Main.Convert)
            converter.edit();
        else
            standard.edit();
    }

    function openMode(index) {
        options.close();
        mode = index;
        historyButton.checked = false;
        if (mode < Main.Convert)
            standard.positionKeys();
        focusPage();
    }

    Shortcut { sequence: "Ctrl+1"; enabled: !root.lifecycleBlocked; onActivated: root.openMode(Main.Standard) }
    Shortcut { sequence: "Ctrl+2"; enabled: !root.lifecycleBlocked; onActivated: root.openMode(Main.Scientific) }
    Shortcut { sequence: "Ctrl+3"; enabled: !root.lifecycleBlocked; onActivated: root.openMode(Main.Convert) }
    Shortcut { sequence: "Ctrl+4"; enabled: !root.lifecycleBlocked; onActivated: root.openMode(Main.Programmer) }
    Shortcut {
        sequence: "Ctrl+H"
        enabled: !root.lifecycleBlocked
        onActivated: historyButton.toggle()
    }
    header: ShellAppHeader {
        appId: "Calculator"
        ShellAction {
            id: historyButton
            objectName: "calculatorHistory"
            enabled: !root.lifecycleBlocked
            glyph: checked ? "arrow-left" : "history"
            hint: checked ? qsTr("Back") : root.calculator.historyError ? qsTr("History ⚠") : qsTr("History")
            checkable: true
            onCheckedChanged: {
                if (checked)
                    history.forceActiveFocus();
                else
                    root.focusPage();
            }
        }
        ShellAction {
            id: more
            objectName: "calculatorOptions"
            glyph: "ellipsis"
            hint: qsTr("Calculator options")
            enabled: !root.lifecycleBlocked
            onClicked: options.open()
            Popup {
                id: options
                y: more.height + 4
                x: more.width - width
                width: 222
                margins: 8
                padding: 12
                focus: true
                onClosed: {
                    if (!historyButton.checked)
                        root.focusPage();
                }
                background: Rectangle {
                    radius: ControlMetrics.menuRadius
                    color: ShellTheme.floating
                    border.color: ShellTheme.divider
                }
                contentItem: ColumnLayout {
                    spacing: 8
                    Label { text: qsTr("Mode"); color: ShellTheme.onSurfaceMuted }
                    ShellComboBox {
                        objectName: "calculatorMode"
                        Layout.fillWidth: true
                        model: [qsTr("Standard"), qsTr("Scientific"), qsTr("Convert"), qsTr("Programmer")]
                        Accessible.name: qsTr("Calculator mode")
                        currentIndex: root.mode
                        onActivated: index => root.openMode(index)
                    }
                    Label {
                        visible: root.mode !== Main.Programmer
                        text: qsTr("Precision")
                        color: ShellTheme.onSurfaceMuted
                    }
                    ShellComboBox {
                        objectName: "calculatorPrecision"
                        visible: root.mode !== Main.Programmer
                        Layout.fillWidth: true
                        model: [qsTr("10 digits"), qsTr("16 digits"), qsTr("34 digits")]
                        Accessible.name: qsTr("Significant digits")
                        currentIndex: [10, 16, 34].indexOf(root.calculator.precision)
                        onActivated: index => {
                            root.calculator.precision = [10, 16, 34][index];
                            options.close();
                        }
                    }
                    ShellSwitch {
                        objectName: "calculatorExpanded"
                        visible: root.mode === Main.Standard
                        text: qsTr("Extra keys and memory")
                        checked: root.expanded
                        onToggled: root.expanded = checked
                    }
                }
            }
        }
    }
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: root.width < 380 ? 12 : 17
        spacing: 8
        enabled: !root.lifecycleBlocked
        Label {
            visible: historyButton.checked
            text: qsTr("History")
            Layout.fillWidth: true
            color: ShellTheme.onBackground
            font.pixelSize: 20
            font.weight: Font.DemiBold
        }
        Label {
            Layout.fillWidth: true
            visible: !!text
            text: root.calculator.preferenceError
            color: ShellTheme.onBackground
            wrapMode: Text.Wrap
        }
        StandardPage {
            id: standard
            scientific: root.mode === Main.Scientific
            extraKeys: scientific || root.expanded
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            visible: !historyButton.checked && root.mode < Main.Convert
            calculator: root.calculator
        }
        ConverterPage {
            id: converter
            visible: !historyButton.checked && root.mode === Main.Convert
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            calculator: root.calculator
            onUseRequested: value => root.useNumber(value)
        }
        ProgrammerPage {
            id: programmer
            visible: !historyButton.checked && root.mode === Main.Programmer
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            calculator: root.calculator
            onUseRequested: value => root.useNumber(value)
        }
        HistoryPage {
            id: history
            visible: historyButton.checked
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumWidth: 0
            Layout.minimumHeight: 0
            calculator: root.calculator
            onReturnRequested: restored => {
                if (restored && root.mode >= Main.Convert)
                    root.openMode(Main.Standard);
                else
                    historyButton.checked = false;
                if (restored)
                    standard.finishRestore();
            }
        }
    }
}
