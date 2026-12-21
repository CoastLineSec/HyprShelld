pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Item {
    id: bar
    required property var tabs
    required property var editor
    readonly property var stats: tabs.statistics
    readonly property var settings: tabs.statisticsPreferences
    readonly property bool dialogOpen: details.visible
    readonly property bool enabledCounts: settings.words || settings.characters || settings.lines
        || settings.paragraphs || settings.readingTime
    readonly property var active: stats.selected ? stats.selection : stats.document
    signal dismissed()

    implicitHeight: 26

    function open() { details.open(); }

    // Selection changes can arrive before the editor forwards its new text.
    function updateSelection() {
        if (editor)
            stats.select(editor.selectionStart, editor.selectionEnd);
    }
    onEditorChanged: Qt.callLater(updateSelection)
    Connections {
        target: bar.tabs
        function onCurrentChanged() { Qt.callLater(bar.updateSelection); }
    }
    Connections {
        target: bar.editor
        function onSelectionStartChanged() { Qt.callLater(bar.updateSelection); }
        function onSelectionEndChanged() { Qt.callLater(bar.updateSelection); }
    }

    function duration(words: int, speed: int): string {
        const seconds = Math.ceil(words * 60 / speed);
        if (seconds < 60)
            return qsTr("%1 s").arg(seconds);
        if (seconds < 3600)
            return seconds % 60 ? qsTr("%1 min %2 s").arg(Math.floor(seconds / 60)).arg(seconds % 60)
                                : qsTr("%1 min").arg(seconds / 60);
        const minutes = Math.ceil(seconds / 60);
        return minutes % 60 ? qsTr("%1 h %2 min").arg(Math.floor(minutes / 60)).arg(minutes % 60)
                            : qsTr("%1 h").arg(minutes / 60);
    }

    function summary(shortForm: bool): string {
        if (!enabledCounts)
            return "";
        if (stats.busy)
            return qsTr("Counting…");
        const values = [];
        if (settings.words)
            values.push(shortForm ? qsTr("%1 w").arg(active.words)
                : active.words === 1 ? qsTr("1 word") : qsTr("%1 words").arg(active.words));
        if (settings.characters)
            values.push(shortForm ? qsTr("%1 ch").arg(active.characters)
                : active.characters === 1 ? qsTr("1 character") : qsTr("%1 characters").arg(active.characters));
        if (settings.lines)
            values.push(shortForm ? qsTr("%1 ln").arg(active.lines)
                : active.lines === 1 ? qsTr("1 line") : qsTr("%1 lines").arg(active.lines));
        if (settings.paragraphs)
            values.push(shortForm ? qsTr("%1 ¶").arg(active.paragraphs)
                : active.paragraphs === 1 ? qsTr("1 paragraph") : qsTr("%1 paragraphs").arg(active.paragraphs));
        if (settings.readingTime) {
            const time = duration(active.words, settings.wordsPerMinute);
            values.push(shortForm ? time : qsTr("%1 read").arg(time));
        }
        if (stats.selected)
            values.unshift(qsTr("Selected"));
        return values.join("  ·  ");
    }

    TextMetrics { id: full; font: button.font; text: bar.summary(false) }
    TextMetrics { id: compact; font: button.font; text: bar.summary(true) }
    ShellToolButton {
        id: button
        objectName: "statisticsStatus"
        visible: bar.enabledCounts && bar.width >= 42
        height: bar.height
        width: Math.min(implicitWidth, bar.width)
        horizontalPadding: 6
        font.pixelSize: 12
        palette.buttonText: bar.stats.selected ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
        text: full.advanceWidth + 14 <= bar.width ? full.text
            : compact.advanceWidth + 14 <= bar.width ? compact.text : qsTr("Stats")
        Accessible.name: qsTr("Document statistics, %1").arg(full.text)
        ToolTip.text: full.text + "\n" + qsTr("Document statistics (Ctrl+Shift+I)")
        ToolTip.visible: hovered
        ToolTip.delay: 450
        onClicked: bar.open()
    }

    ShellAppDialog {
        id: details
        objectName: "statisticsDialog"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(498, parent.width - 24)
        height: Math.min(implicitHeight, parent.height - 16)
        title: qsTr("Document Statistics")
        modal: true
        focus: true
        closePolicy: Popup.CloseOnEscape
        property bool failed: false
        onClosed: bar.dismissed()
        onAboutToShow: {
            failed = false;
            words.checked = bar.settings.words;
            characters.checked = bar.settings.characters;
            lines.checked = bar.settings.lines;
            paragraphs.checked = bar.settings.paragraphs;
            reading.checked = bar.settings.readingTime;
            speed.value = bar.settings.wordsPerMinute;
        }

        component Indicator: ShellCheckBox {
            Accessible.name: qsTr("Show %1 in the status bar").arg(text)
            Layout.fillWidth: true
        }
        component Heading: Label {
            color: ShellTheme.onSurfaceMuted
            font.pixelSize: 12
            font.weight: Font.DemiBold
        }
        component Count: Label {
            required property string metric
            property bool selected: false
            readonly property var dataRow: selected ? bar.stats.selection : bar.stats.document
            readonly property var value: dataRow[metric === "readingTime" ? "words" : metric]
            objectName: (selected ? "selection_" : "document_") + metric
            Layout.alignment: Qt.AlignRight
            text: selected && !bar.stats.selected ? "—" : value === undefined ? "…"
                : metric === "readingTime" ? bar.duration(value, speed.value) : value.toLocaleString(Qt.locale(), 'f', 0)
            color: selected ? (bar.stats.selected ? ShellTheme.accentText : ShellTheme.onSurfaceMuted) : ShellTheme.onSurface
            font.weight: Font.Medium
        }

        contentItem: ColumnLayout {
            spacing: 10
            ShellScrollView {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                implicitHeight: options.implicitHeight
                clip: true
                revealFocus: true
                stableGutter: true
                contentWidth: availableWidth
                ColumnLayout {
                    id: options
                    width: parent.width - 10
                    spacing: 10
                    GridLayout {
                        columns: 3
                        columnSpacing: details.width > 440 ? 24 : 10
                        rowSpacing: 4
                        Layout.fillWidth: true
                        Heading { text: qsTr("Status bar") }
                        Heading { text: qsTr("Document"); Layout.alignment: Qt.AlignRight }
                        Heading { text: qsTr("Selection"); Layout.alignment: Qt.AlignRight }

                        Indicator { id: words; objectName: "showWords"; text: qsTr("Words") }
                        Count { metric: "words" }
                        Count { metric: "words"; selected: true }

                        Indicator { id: characters; objectName: "showCharacters"; text: qsTr("Characters") }
                        Count { metric: "characters" }
                        Count { metric: "characters"; selected: true }

                        Indicator { id: lines; objectName: "showLines"; text: qsTr("Lines") }
                        Count { metric: "lines" }
                        Count { metric: "lines"; selected: true }

                        Indicator { id: paragraphs; objectName: "showParagraphs"; text: qsTr("Paragraphs") }
                        Count { metric: "paragraphs" }
                        Count { metric: "paragraphs"; selected: true }

                        Indicator { id: reading; objectName: "showReadingTime"; text: qsTr("Reading time") }
                        Count { metric: "readingTime" }
                        Count { metric: "readingTime"; selected: true }
                    }
                    Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: ShellTheme.outline }
                    RowLayout {
                        Label {
                            Layout.fillWidth: true
                            color: ShellTheme.onSurface
                            text: qsTr("Words per minute")
                        }
                        ShellSpinBox {
                            id: speed
                            objectName: "readingSpeed"
                            from: 50
                            to: 1000
                            editable: true
                            Accessible.name: qsTr("Reading speed in words per minute")
                        }
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.Wrap
                        color: ShellTheme.onSurfaceMuted
                        text: qsTr("Choose what appears in the status bar. Select text in the editor to see its counts alongside the document totals.")
                    }
                }
            }
            Label {
                visible: details.failed
                objectName: "statisticsError"
                Layout.fillWidth: true
                color: ShellTheme.error
                wrapMode: Text.Wrap
                text: qsTr("Could not save statistics preferences. Check local storage and try again.")
            }
            RowLayout {
                ShellToolButton {
                    objectName: "statisticsDefaults"
                    text: qsTr("Defaults")
                    onClicked: {
                        words.checked = characters.checked = true;
                        lines.checked = paragraphs.checked = reading.checked = false;
                        speed.value = 200;
                    }
                }
                Item { Layout.fillWidth: true }
                ShellButton {
                    objectName: "cancelStatistics"
                    text: qsTr("Cancel")
                    onClicked: details.reject()
                }
                ShellButton {
                    objectName: "applyStatistics"
                    text: qsTr("Apply")
                    highlighted: true
                    onClicked: {
                        if (bar.tabs.setStatisticsPreferences(words.checked, characters.checked, lines.checked,
                                paragraphs.checked, reading.checked, speed.value))
                            details.accept();
                        else
                            details.failed = true;
                    }
                }
            }
        }
    }
}
