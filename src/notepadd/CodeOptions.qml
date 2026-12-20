pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog
    required property var tabs
    required property var page
    property bool failed: false

    objectName: "codeOptions"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(416, parent.width - 24)
    height: Math.min(implicitHeight, parent.height - 16)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Code Mode")
    onAboutToShow: {
        failed = false;
        if (page.codeMode) {
            if (language.count === 0)
                language.model = [qsTr("Automatic"), "Plain Text"].concat(tabs.codeLanguages());
            language.currentIndex = Math.max(0, language.find(page.choice));
        }
        widthInput.value = tabs.tabWidth;
        spaces.checked = tabs.indentSpaces;
        automatic.checked = tabs.autoIndent;
    }

    contentItem: ColumnLayout {
        spacing: 8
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
                width: parent.width - 12
                spacing: 8
                RowLayout {
                    visible: !!dialog.page?.codeMode
                    Label { text: qsTr("Language"); color: ShellTheme.onSurface }
                    ShellComboBox {
                        id: language
                        objectName: "codeLanguage"
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        Accessible.name: qsTr("Language for this tab")
                    }
                }
                RowLayout {
                    Label { Layout.fillWidth: true; text: qsTr("Tab width"); color: ShellTheme.onSurface }
                    ShellSpinBox {
                        id: widthInput
                        objectName: "tabWidth"
                        from: 1
                        to: 8
                        Accessible.name: qsTr("Tab width")
                    }
                }
                ShellSwitch {
                    id: spaces
                    objectName: "indentSpaces"
                    Layout.fillWidth: true
                    text: qsTr("Insert spaces instead of tabs")
                }
                ShellSwitch {
                    id: automatic
                    objectName: "autoIndent"
                    Layout.fillWidth: true
                    text: qsTr("Auto-indent new lines")
                }
                Label {
                    Layout.fillWidth: true
                    text: dialog.failed ? qsTr("Could not save preferences. Check local storage and try again.")
                                        : dialog.page?.codeMode ? qsTr("Language applies to this tab. Indentation applies to all code tabs.")
                                        : qsTr("Use F9 to switch the current tab to Code Mode.")
                    color: dialog.failed ? ShellTheme.error : ShellTheme.onSurfaceMuted
                    wrapMode: Text.Wrap
                }
            }
        }
        RowLayout {
            ShellToolButton {
                objectName: "codeDefaults"
                text: qsTr("Defaults")
                onClicked: {
                    language.currentIndex = 0;
                    widthInput.value = 4;
                    spaces.checked = true;
                    automatic.checked = true;
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); onClicked: dialog.reject() }
            ShellButton {
                objectName: "applyCodeOptions"
                text: qsTr("Apply")
                highlighted: true
                onClicked: {
                    if (!dialog.tabs.setCodePreferences(widthInput.value, spaces.checked, automatic.checked)) {
                        dialog.failed = true;
                        return;
                    }
                    if (dialog.page.codeMode)
                        dialog.page.choice = language.currentIndex > 0 ? language.currentText : "";
                    dialog.accept();
                }
            }
        }
    }
}
