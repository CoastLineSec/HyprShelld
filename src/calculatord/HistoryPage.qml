pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

FocusScope {
    id: page
    objectName: "calculatorHistoryPage"
    required property var calculator
    signal returnRequested(bool restored)

    readonly property var entries: calculator.history
    property int copiedIndex: -1
    onEntriesChanged: copiedIndex = -1
    Keys.onEscapePressed: returnRequested(false)

    function use(index, result) {
        if (index >= 0 && calculator.restoreEntry(index, result))
            returnRequested(true);
    }

    function copy(index) {
        if (index >= 0 && calculator.copyEntry(index)) {
            copiedIndex = index;
            copied.restart();
        }
    }

    Timer {
        id: copied
        interval: 1300
        onTriggered: page.copiedIndex = -1
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        ShellSwitchDelegate {
            id: remember
            objectName: "historyRemember"
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            text: qsTr("Keep history after closing")
            checked: page.calculator.rememberHistory
            Accessible.description: retention.text
            onToggled: {
                if (!page.calculator.setRememberHistory(checked))
                    checked = Qt.binding(() => page.calculator.rememberHistory);
            }
        }
        Label {
            id: retention
            objectName: "historyRetention"
            Layout.fillWidth: true
            Layout.leftMargin: 6
            Layout.rightMargin: 6
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            text: remember.checked ? qsTr("Turning this off removes saved history from this device. Current entries stay until you close Calculator.")
                : qsTr("History is temporary. Turn this on to save current and future calculations on this device.")
        }
        Label {
            objectName: "historyError"
            Layout.fillWidth: true
            visible: text.length > 0
            wrapMode: Text.Wrap
            color: ShellTheme.error
            textFormat: Text.PlainText
            text: page.calculator.historyError
            Accessible.role: Accessible.AlertMessage
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.leftMargin: 6
            Label {
                Layout.fillWidth: true
                color: ShellTheme.onBackground
                font.pixelSize: 17
                font.weight: Font.DemiBold
                text: qsTr("Calculations (%1)").arg(page.entries.length)
                Accessible.role: Accessible.Heading
            }
            ShellButton {
                objectName: "historyClear"
                text: qsTr("Clear all")
                enabled: page.entries.length > 0
                onClicked: confirmClear.open()
            }
        }
        Label {
            objectName: "historyEmpty"
            Layout.fillWidth: true
            Layout.fillHeight: true
            visible: page.entries.length === 0
            horizontalAlignment: Text.AlignHCenter
            verticalAlignment: Text.AlignVCenter
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            text: qsTr("Press Enter or = to add a calculation to history.")
        }
        ListView {
            id: list
            objectName: "historyList"
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            visible: count > 0
            focus: true
            activeFocusOnTab: true
            clip: true
            spacing: ControlMetrics.panelGap
            model: page.entries
            boundsBehavior: Flickable.StopAtBounds
            ScrollBar.vertical: ShellScrollBar { id: scrollBar }

            Keys.onPressed: event => {
                if (currentIndex < 0)
                    return;
                if (event.matches(StandardKey.Copy))
                    page.copy(currentIndex);
                else if (event.key === Qt.Key_Enter || event.key === Qt.Key_Return)
                    page.use(currentIndex, false);
                else if (event.key === Qt.Key_Delete)
                    page.calculator.removeEntry(currentIndex);
                else
                    return;
                event.accepted = true;
            }

            delegate: Pane {
                id: row
                required property int index
                required property var modelData
                objectName: "historyEntry" + index
                width: list.width - scrollBar.width
                padding: 8
                Accessible.name: qsTr("%1 equals %2").arg(modelData.expression).arg(modelData.result)
                background: ShellSectionBackground {
                    border.color: row.ListView.isCurrentItem && list.activeFocus
                        ? ControlMetrics.focusColor : ShellTheme.outline
                    border.width: row.ListView.isCurrentItem && list.activeFocus
                        ? ControlMetrics.focusWidth : ControlMetrics.borderWidth
                }
                contentItem: ColumnLayout {
                    spacing: 4
                    RowLayout {
                        Layout.fillWidth: true
                        Label {
                            objectName: "historyContext" + row.index
                            visible: !!text
                            text: {
                                const record = row.modelData;
                                const details = [];
                                if (/(?:sin|cos|tan)\s*\(/i.test(record.expression))
                                    details.push(record.degrees ? "DEG" : "RAD");
                                if (record.approximate && record.precision)
                                    details.push(qsTr("%1 digits").arg(record.precision));
                                return details.join(" · ");
                            }
                            font.pixelSize: 12
                            font.weight: Font.Medium
                            color: ShellTheme.appAccent("Calculator")
                        }
                        Label {
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            LayoutMirroring.enabled: false
                            horizontalAlignment: Text.AlignRight
                            elide: Text.ElideLeft
                            textFormat: Text.PlainText
                            color: ShellTheme.onSurfaceMuted
                            text: row.modelData.expression
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        LayoutMirroring.enabled: false
                        horizontalAlignment: Text.AlignRight
                        wrapMode: Text.WrapAnywhere
                        textFormat: Text.PlainText
                        font.pixelSize: 20
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        text: (row.modelData.approximate ? "≈ " : "") + row.modelData.result
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 3
                        HistoryButton {
                            objectName: "historyEdit" + row.index
                            text: qsTr("Edit")
                            Accessible.name: qsTr("Edit expression %1").arg(row.modelData.expression)
                            onClicked: page.use(row.index, false)
                        }
                        HistoryButton {
                            objectName: "historyUse" + row.index
                            text: qsTr("Use result")
                            Accessible.name: qsTr("Use result %1").arg(row.modelData.result)
                            onClicked: page.use(row.index, true)
                        }
                        HistoryButton {
                            objectName: "historyCopy" + row.index
                            text: row.index === page.copiedIndex ? qsTr("Copied") : qsTr("Copy")
                            Accessible.name: qsTr("Copy result %1").arg(row.modelData.result)
                            onClicked: page.copy(row.index)
                        }
                        HistoryButton {
                            objectName: "historyRemove" + row.index
                            text: qsTr("Remove")
                            Accessible.name: qsTr("Remove calculation %1").arg(row.modelData.expression)
                            flat: true
                            onClicked: page.calculator.removeEntry(row.index)
                        }
                    }
                }
            }
        }
    }

    component HistoryButton: ShellButton {
        Layout.fillWidth: true
        Layout.preferredWidth: contentItem.implicitWidth + 12
        Layout.minimumWidth: 0
        horizontalPadding: 3
    }

    ShellAppDialog {
        id: confirmClear
        objectName: "historyConfirm"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(356, page.width)
        modal: true
        title: qsTr("Clear all calculation history?")
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: {
            close();
            page.calculator.clearHistory();
        }
    }
}
