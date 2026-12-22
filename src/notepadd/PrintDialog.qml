pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import HyprShelld.NoteReader 1.0
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var job
    required property var page
    readonly property bool narrow: width < 716
    property bool setup: false
    property bool initialized: false
    readonly property bool blocked: job.saving || picker.visible || overwrite.visible || printer.visible
    readonly property var options: ({
        selection: selection.checked,
        markdown: markdown.checked,
        paper: paper.currentIndex,
        landscape: orientation.currentIndex === 1,
        top: topMargin.value, bottom: bottomMargin.value,
        left: leftMargin.value, right: rightMargin.value,
        header: headerText.text, footer: footerText.text,
        pageNumbers: numbers.checked, lineNumbers: lines.checked
    })

    objectName: "printDialog"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(1016, parent.width - 20)
    height: Math.min(780, parent.height - 16)
    modal: true
    focus: true
    closePolicy: blocked ? Popup.NoAutoClose : Popup.CloseOnEscape
    title: qsTr("Print preview")

    onAboutToShow: {
        setup = false;
        const editor = page.editor;
        job.begin(page.codeMode, editor.font.family, editor.selectionStart, editor.selectionEnd, editor.textDocument);
        selection.checked = job.hasSelection;
        markdown.checked = page.markdown;
        lines.checked = false;
        settings.contentItem.contentY = 0;
        preview.zoom = 1;
        initialized = true;
        job.configure(options);
    }
    onOptionsChanged: if (initialized) job.configure(options)
    onAboutToHide: initialized = false
    onClosed: {
        job.clear();
        // Keep private text out of subsequent previews, including other tabs.
        headerText.clear();
        footerText.clear();
    }

    Connections {
        target: dialog.job
        function onConfirmOverwrite() { overwrite.open(); }
        function onPrinted() { printer.close(); }
        function onChanged() {
            if (overwrite.visible && !dialog.job.destination)
                overwrite.close();
            if (dialog.job.rendering)
                preview.contentX = preview.contentY = 0;
        }
    }

    FileDialog {
        id: picker
        objectName: "pdfPicker"
        title: qsTr("Export PDF")
        fileMode: FileDialog.SaveFile
        defaultSuffix: "pdf"
        nameFilters: [qsTr("PDF documents (*.pdf)")]
        options: FileDialog.DontConfirmOverwrite
        onAccepted: dialog.job.exportPdf(selectedFile)
    }

    component Detail: Label {
        color: ShellTheme.onSurfaceMuted
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
    }

    component SubDialog: ShellAppDialog {
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(440, parent.width - 24)
        height: Math.min(implicitHeight, parent.height - 12)
        modal: true
        focus: true
        closePolicy: dialog.job.saving ? Popup.NoAutoClose : Popup.CloseOnEscape
    }

    SubDialog {
        id: overwrite
        title: qsTr("Replace PDF?")
        onRejected: dialog.job.replacePdf(false)
        contentItem: ColumnLayout {
            spacing: 10
            Detail {
                text: qsTr("A file already exists here. Replacing it will remove the previous version.")
            }
            Detail {
                objectName: "replacePdfName"
                text: dialog.job.destination
                color: ShellTheme.onSurface
                maximumLineCount: 3
                elide: Text.ElideMiddle
            }
            RowLayout {
                Item { Layout.fillWidth: true }
                ShellButton {
                    objectName: "cancelPdfReplace"
                    text: qsTr("Cancel")
                    onClicked: overwrite.reject()
                }
                ShellButton {
                    objectName: "confirmPdfReplace"
                    text: qsTr("Replace")
                    onClicked: { overwrite.close(); dialog.job.replacePdf(true); }
                }
            }
        }
    }

    SubDialog {
        id: printer
        title: qsTr("Print document")
        onAboutToShow: {
            copies.value = 1;
            dialog.job.findPrinters();
        }
        contentItem: ColumnLayout {
            spacing: 8
            ShellComboBox {
                id: queue
                objectName: "printQueue"
                Layout.fillWidth: true
                Layout.minimumWidth: 0
                Accessible.name: qsTr("Printer")
                enabled: !dialog.job.saving && count > 0
                model: dialog.job.printers
                displayText: dialog.job.discovering ? qsTr("Looking for printers…")
                    : count ? currentText : qsTr("No printers available")
            }
            RowLayout {
                Label {
                    Layout.fillWidth: true
                    color: ShellTheme.onSurface
                    text: qsTr("Copies")
                }
                ShellSpinBox {
                    id: copies
                    objectName: "printCopies"
                    from: 1
                    to: 99
                    enabled: !dialog.job.saving
                    Accessible.name: qsTr("Copies")
                }
            }
            Detail {
                objectName: "printQueueNotice"
                text: dialog.job.printerError || dialog.job.error
                    || qsTr("%1 · %2 · %3").arg(paper.currentText).arg(orientation.currentText)
                        .arg(dialog.job.count === 1 ? qsTr("1 page per copy")
                                                   : qsTr("%1 pages per copy").arg(dialog.job.count))
                color: dialog.job.printerError || dialog.job.error ? ShellTheme.error : ShellTheme.onSurfaceMuted
            }
            RowLayout {
                ShellToolButton {
                    text: qsTr("Refresh")
                    enabled: dialog.job.ready && !dialog.job.discovering
                    onClicked: dialog.job.findPrinters()
                }
                Item { Layout.fillWidth: true }
                ShellButton {
                    objectName: "cancelPrint"
                    text: qsTr("Cancel")
                    enabled: !dialog.job.saving
                    onClicked: printer.reject()
                }
                ShellButton {
                    objectName: "submitPrint"
                    highlighted: true
                    enabled: dialog.job.ready && !dialog.job.discovering && queue.currentIndex >= 0
                    text: dialog.job.saving ? qsTr("Sending…") : qsTr("Print")
                    onClicked: dialog.job.print(queue.currentText, copies.value)
                }
            }
        }
    }

    component Margin: ColumnLayout {
        id: margin
        required property string label
        required property string controlName
        property alias value: input.value

        spacing: 2
        Layout.fillWidth: true
        Label { text: margin.label; color: ShellTheme.onSurfaceMuted }
        ShellSpinBox {
            id: input
            objectName: margin.controlName
            Accessible.name: qsTr("%1 margin in millimeters").arg(margin.label)
            Layout.fillWidth: true
            Layout.minimumWidth: 0
            from: 0
            to: 50
            value: 15
        }
    }

    contentItem: ColumnLayout {
        spacing: 8

        RowLayout {
            visible: dialog.narrow
            Layout.fillWidth: true
            ShellToolButton {
                objectName: "showPrintPreview"
                text: qsTr("Preview")
                Layout.fillWidth: true
                checked: !dialog.setup
                onClicked: dialog.setup = false
            }
            ShellToolButton {
                objectName: "showPageSetup"
                text: qsTr("Page setup")
                Layout.fillWidth: true
                checked: dialog.setup
                onClicked: dialog.setup = true
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: 0
            spacing: 14
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.minimumHeight: 0
                visible: !dialog.narrow || !dialog.setup
                spacing: 5
                Rectangle {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    Layout.minimumHeight: 0
                    color: Qt.alpha(ShellTheme.onSurface, 0.06)
                    radius: ControlMetrics.fieldRadius
                    Flickable {
                        id: preview
                        objectName: "printViewport"
                        property real zoom: 1
                        readonly property real scaleToFit: Math.min(width / Math.max(1, sheet.implicitWidth),
                                                                  height / Math.max(1, sheet.implicitHeight))
                        readonly property real paperWidth: sheet.implicitWidth * scaleToFit * zoom
                        readonly property real paperHeight: sheet.implicitHeight * scaleToFit * zoom
                        anchors.fill: parent
                        anchors.margins: 10
                        visible: dialog.job.count > 0 && !dialog.job.rendering
                        clip: true
                        contentWidth: Math.max(width, paperWidth)
                        contentHeight: Math.max(height, paperHeight)
                        boundsBehavior: Flickable.StopAtBounds
                        ScrollBar.vertical: ShellScrollBar {}
                        ScrollBar.horizontal: ShellScrollBar {}
                        NotePicture {
                            id: sheet
                            objectName: "printPage"
                            x: preview.contentX
                            y: preview.contentY
                            width: preview.width
                            height: preview.height
                            target: Qt.rect((preview.contentWidth - preview.paperWidth) / 2 - x,
                                            (preview.contentHeight - preview.paperHeight) / 2 - y,
                                            preview.paperWidth, preview.paperHeight)
                            picture: dialog.job.image
                            Accessible.name: qsTr("Print preview, page %1 of %2").arg(dialog.job.page).arg(dialog.job.count)
                        }
                    }
                    Label {
                        anchors.centerIn: parent
                        visible: dialog.job.rendering
                        text: qsTr("Preparing preview…")
                        color: ShellTheme.onSurfaceMuted
                    }
                }
                RowLayout {
                    Layout.fillWidth: true
                    spacing: 3
                    ShellToolButton {
                        objectName: "previousPrintPage"
                        text: "‹"
                        font.pixelSize: 22
                        Accessible.name: qsTr("Previous page")
                        enabled: dialog.job.ready && dialog.job.page > 1
                        onClicked: dialog.job.goTo(dialog.job.page - 1)
                    }
                    Label {
                        objectName: "printPageCount"
                        text: dialog.job.count ? qsTr("%1 of %2").arg(dialog.job.page).arg(dialog.job.count) : "—"
                        color: ShellTheme.onSurface
                    }
                    ShellToolButton {
                        objectName: "nextPrintPage"
                        text: "›"
                        font.pixelSize: 22
                        Accessible.name: qsTr("Next page")
                        enabled: dialog.job.ready && dialog.job.page < dialog.job.count
                        onClicked: dialog.job.goTo(dialog.job.page + 1)
                    }
                    Item { Layout.fillWidth: true }
                    ShellToolButton {
                        objectName: "printZoomOut"
                        text: "−"
                        Accessible.name: qsTr("Zoom out")
                        enabled: preview.zoom > 1
                        onClicked: preview.zoom -= 0.5
                    }
                    ShellToolButton {
                        objectName: "printZoomFit"
                        text: preview.zoom === 1 ? qsTr("Fit") : Math.round(preview.zoom * 100) + "%"
                        Accessible.name: qsTr("Fit page")
                        onClicked: preview.zoom = 1
                    }
                    ShellToolButton {
                        objectName: "printZoomIn"
                        text: "+"
                        Accessible.name: qsTr("Zoom in")
                        enabled: preview.zoom < 4
                        onClicked: preview.zoom += 0.5
                    }
                }
            }

            ShellScrollView {
                id: settings
                objectName: "printSetup"
                visible: !dialog.narrow || dialog.setup
                enabled: !dialog.blocked
                Layout.fillWidth: dialog.narrow
                Layout.preferredWidth: 312
                Layout.fillHeight: true
                Layout.minimumHeight: 0
                clip: true
                revealFocus: true
                stableGutter: true
                contentWidth: availableWidth
                ColumnLayout {
                    width: parent.width - 8
                    spacing: 7
                    Label {
                        text: qsTr("Page setup")
                        visible: !dialog.narrow
                        color: ShellTheme.onSurface
                        font.bold: true
                    }
                    Detail {
                        visible: !!dialog.page && (dialog.page.note.localImageCount > 0 || dialog.page.note.originalImages >= 0)
                        text: qsTr("The original formatting and attached pictures stay in the note.")
                    }
                    ShellSwitch {
                        id: selection
                        objectName: "printSelection"
                        Layout.fillWidth: true
                        visible: dialog.job.hasSelection
                        text: qsTr("Selection only")
                    }
                    ShellSwitch {
                        id: markdown
                        objectName: "printMarkdown"
                        Layout.fillWidth: true
                        text: qsTr("Render Markdown")
                    }
                    ShellSwitch {
                        id: lines
                        objectName: "printLineNumbers"
                        Layout.fillWidth: true
                        visible: dialog.job.code && !markdown.checked
                        text: qsTr("Show code line numbers")
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        ShellComboBox {
                            id: paper
                            objectName: "printPaper"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Accessible.name: qsTr("Paper size")
                            model: ["A4", qsTr("Letter"), qsTr("Legal"), "A5"]
                        }
                        ShellComboBox {
                            id: orientation
                            objectName: "printOrientation"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                            Accessible.name: qsTr("Orientation")
                            model: [qsTr("Portrait"), qsTr("Landscape")]
                        }
                    }
                    Label { text: qsTr("Margins (mm)"); color: ShellTheme.onSurface }
                    GridLayout {
                        Layout.fillWidth: true
                        columns: 2
                        columnSpacing: 10
                        rowSpacing: 6
                        Margin { id: topMargin; controlName: "marginTop"; label: qsTr("Top") }
                        Margin { id: bottomMargin; controlName: "marginBottom"; label: qsTr("Bottom") }
                        Margin { id: leftMargin; controlName: "marginLeft"; label: qsTr("Left") }
                        Margin { id: rightMargin; controlName: "marginRight"; label: qsTr("Right") }
                    }
                    Label { text: qsTr("Header and footer"); color: ShellTheme.onSurface }
                    ShellTextField {
                        id: headerText
                        objectName: "printHeader"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Header")
                        Accessible.name: placeholderText
                        maximumLength: 200
                    }
                    ShellTextField {
                        id: footerText
                        objectName: "printFooter"
                        Layout.fillWidth: true
                        placeholderText: qsTr("Footer")
                        Accessible.name: placeholderText
                        maximumLength: 200
                    }
                    ShellSwitch {
                        id: numbers
                        objectName: "printPageNumbers"
                        Layout.fillWidth: true
                        text: qsTr("Show page numbers")
                        checked: true
                    }
                    ShellToolButton {
                        objectName: "resetPageSetup"
                        text: qsTr("Reset page setup")
                        onClicked: {
                            paper.currentIndex = orientation.currentIndex = 0;
                            topMargin.value = bottomMargin.value = leftMargin.value = rightMargin.value = 15;
                            headerText.clear();
                            footerText.clear();
                            numbers.checked = true;
                            lines.checked = false;
                        }
                    }
                }
            }
        }

        Detail {
            objectName: "printMessage"
            visible: text.length > 0
            text: dialog.job.error || dialog.job.notice
            color: dialog.job.error ? ShellTheme.error : ShellTheme.accentText
            maximumLineCount: 2
            elide: Text.ElideMiddle
        }

        RowLayout {
            spacing: 6
            ShellButton {
                objectName: "closePrintDialog"
                text: qsTr("Close")
                enabled: !dialog.blocked
                onClicked: dialog.close()
            }
            Item { Layout.fillWidth: true }
            ShellButton {
                objectName: "exportPdf"
                text: qsTr("Export PDF…")
                enabled: dialog.job.ready && !dialog.blocked
                onClicked: picker.open()
            }
            ShellButton {
                objectName: "choosePrinter"
                text: qsTr("Print…")
                highlighted: true
                enabled: dialog.job.ready && !dialog.blocked
                onClicked: printer.open()
            }
        }
    }
}
