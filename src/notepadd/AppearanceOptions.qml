pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog

    required property var tabs
    required property bool coding
    required property var families
    property bool code: false
    property bool failed: false
    property var regularDraft
    property var codeDraft
    property var choices: []
    readonly property string family: choices[fontChoice.currentIndex] ?? ""
    readonly property bool missing: !!family && !families.includes(family)
    readonly property string fallback: code ? "monospace" : ShellTheme.fontFamily

    objectName: "appearanceOptions"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(484, parent.width - 24)
    height: Math.min(implicitHeight, parent.height - 16)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Editor appearance")

    function loadMode(isCode: bool) {
        code = isCode;
        const values = code ? codeDraft : regularDraft;
        const fonts = [""].concat(families);
        const names = [code ? qsTr("Default · Monospace") : qsTr("Default · Desktop font")].concat(families);
        if (!fonts.includes(values.family)) {
            fonts.push(values.family);
            names.push(qsTr("%1 (unavailable)").arg(values.family));
        }
        choices = fonts;
        fontChoice.model = names;
        fontChoice.currentIndex = fonts.indexOf(values.family);
        sizeInput.value = values.size;
        spacingInput.value = values.spacing;
        wrapLines.checked = values.wrap;
        preview.contentX = preview.contentY = 0;
    }

    function keepMode() {
        const values = { family, size: sizeInput.value, spacing: spacingInput.value, wrap: wrapLines.checked };
        if (code)
            codeDraft = values;
        else
            regularDraft = values;
    }

    onAboutToShow: {
        failed = false;
        regularDraft = tabs.regularAppearance;
        codeDraft = tabs.codeAppearance;
        loadMode(coding);
        controls.contentItem.contentY = 0;
    }

    contentItem: ColumnLayout {
        spacing: 8

        RowLayout {
            Layout.fillWidth: true
            ShellToolButton {
                objectName: "appearanceRegular"
                text: qsTr("Regular text")
                Layout.fillWidth: true
                checked: !dialog.code
                onClicked: { dialog.keepMode(); dialog.loadMode(false); }
            }
            ShellToolButton {
                objectName: "appearanceCode"
                text: qsTr("Code Mode")
                Layout.fillWidth: true
                checked: dialog.code
                onClicked: { dialog.keepMode(); dialog.loadMode(true); }
            }
        }

        ShellSectionBackground {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(136, Math.max(68, (dialog.parent.height - 300) / 2))
            emphasis: ShellTheme.outline
            Flickable {
                id: preview
                anchors.fill: parent
                anchors.margins: parent.height < 95 ? 8 : 12
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                contentWidth: wrapLines.checked ? width : Math.max(width, sample.implicitWidth)
                contentHeight: sample.implicitHeight
                ScrollBar.vertical: ScrollBar {}
                ScrollBar.horizontal: ScrollBar {}
                Text {
                    id: sample
                    objectName: "appearancePreview"
                    width: preview.width
                    color: ShellTheme.onSurface
                    font.family: dialog.family && !dialog.missing ? dialog.family : dialog.fallback
                    font.pixelSize: sizeInput.value
                    lineHeight: spacingInput.value / 100
                    wrapMode: wrapLines.checked ? Text.Wrap : Text.NoWrap
                    textFormat: Text.PlainText
                    text: dialog.code
                        ? "def sunrise(hour):\n    if hour < 7:\n        return \"Good morning\""
                        : qsTr("Morning on the trail\nWe followed the river until the trees gave way to a wide stretch of open sky.")
                }
            }
        }

        ShellScrollView {
            id: controls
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
                spacing: 6
                Label { text: qsTr("Font"); color: ShellTheme.onSurface }
                ShellComboBox {
                    id: fontChoice
                    objectName: "appearanceFont"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    Accessible.name: qsTr("Font family")
                }
                Label {
                    visible: dialog.missing
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: qsTr("This font is unavailable. The default font will be used.")
                    color: ShellTheme.accentText
                }
                GridLayout {
                    columns: 2
                    columnSpacing: 12
                    rowSpacing: 4
                    Layout.fillWidth: true
                    Label { text: qsTr("Size (px)"); color: ShellTheme.onSurface }
                    Label { text: qsTr("Line spacing (%)"); color: ShellTheme.onSurface }
                    ShellSpinBox {
                        id: sizeInput
                        objectName: "appearanceSize"
                        Layout.fillWidth: true
                        from: 10
                        to: 40
                        value: 16
                        Accessible.name: qsTr("Font size in pixels")
                    }
                    ShellSpinBox {
                        id: spacingInput
                        objectName: "appearanceSpacing"
                        Layout.fillWidth: true
                        from: 100
                        to: 200
                        stepSize: 5
                        value: 100
                        Accessible.name: qsTr("Line spacing in percent")
                    }
                }
                ShellSwitch {
                    id: wrapLines
                    objectName: "appearanceWrap"
                    text: qsTr("Wrap long lines")
                    Layout.fillWidth: true
                }
            }
        }
        Label {
            objectName: "appearanceFailure"
            visible: dialog.failed
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: ShellTheme.error
            text: qsTr("Could not save appearance. Check local storage and try again.")
        }
        RowLayout {
            ShellToolButton {
                objectName: "appearanceDefaults"
                text: qsTr("Reset mode")
                onClicked: {
                    fontChoice.currentIndex = 0;
                    sizeInput.value = 16;
                    spacingInput.value = 100;
                    wrapLines.checked = !dialog.code;
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); objectName: "cancelAppearance"; onClicked: dialog.reject() }
            ShellButton {
                text: qsTr("Apply")
                objectName: "applyAppearance"
                highlighted: true
                onClicked: {
                    dialog.keepMode();
                    if (dialog.tabs.setAppearancePreferences(dialog.regularDraft, dialog.codeDraft))
                        dialog.accept();
                    else
                        dialog.failed = true;
                }
            }
        }
    }
}
