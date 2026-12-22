pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
    id: dialog
    required property var spelling
    property bool failed: false
    property bool waiting: false
    property var tags: []
    readonly property string chosen: tags[language.currentIndex] ?? ""
    readonly property string effective: chosen || spelling.automaticLanguage
    readonly property bool available: spelling.languages.includes(effective)

    objectName: "spellingOptions"
    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Math.min(458, parent.width - 24)
    height: Math.min(implicitHeight, parent.height - 16)
    modal: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    title: qsTr("Spelling")

    function languageName(tag: string): string {
        const name = Qt.locale(tag).nativeLanguageName;
        return name && name !== "C" ? qsTr("%1 (%2)").arg(name).arg(tag) : tag;
    }

    function populate() {
        waiting = !spelling.ready;
        const autoTag = spelling.automaticLanguage;
        const names = [autoTag ? qsTr("Automatic · %1").arg(languageName(autoTag)) : qsTr("Automatic")];
        const codes = [""];
        for (const tag of spelling.languages) {
            codes.push(tag);
            names.push(languageName(tag));
        }
        if (!codes.includes(spelling.language)) {
            codes.push(spelling.language);
            names.push(qsTr("%1 (unavailable)").arg(spelling.language));
        }
        tags = codes;
        language.model = names;
        language.currentIndex = codes.indexOf(spelling.language);
    }

    onAboutToShow: {
        failed = false;
        automatic.checked = spelling.enabled;
        code.checked = spelling.codeMode;
        populate();
    }
    Connections {
        target: dialog.spelling
        function onChanged() {
            if (dialog.visible && dialog.waiting && dialog.spelling.ready)
                dialog.populate();
        }
    }

    component Explanation: Label {
        color: ShellTheme.onSurfaceMuted
        textFormat: Text.PlainText
        Layout.fillWidth: true
        Layout.minimumWidth: 0
        wrapMode: Text.Wrap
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
                spacing: 8
                ShellSwitch {
                    id: automatic
                    objectName: "checkSpelling"
                    Layout.fillWidth: true
                    text: qsTr("Check spelling as I type")
                }
                Explanation {
                    text: qsTr("Right-click an underlined word for suggestions. Checks run locally and skip links and email addresses.")
                }
                Label {
                    text: qsTr("Dictionary")
                    color: ShellTheme.onSurface
                }
                ShellComboBox {
                    id: language
                    objectName: "spellingLanguage"
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    enabled: dialog.spelling.ready
                    Accessible.name: qsTr("Dictionary language")
                }
                Explanation {
                    objectName: "spellingNotice"
                    visible: text.length > 0
                    color: ShellTheme.accentText
                    text: !dialog.spelling.ready ? qsTr("Loading dictionaries…")
                        : !dialog.spelling.languages.length ? qsTr("No local dictionary found. Install a Hunspell language pack and restart Notepadd.")
                        : !dialog.available ? qsTr("No matching dictionary. Choose an installed language.")
                        : dialog.spelling.enabled && dialog.chosen === dialog.spelling.language && !dialog.spelling.dictionary
                            ? qsTr("This dictionary could not be opened. Choose another language or check its installation.")
                        : dialog.spelling.truncated ? qsTr("Only part of this document was checked. Correct or ignore flagged words to check more.")
                        : ""
                }
                ShellSwitch {
                    id: code
                    objectName: "spellCodeMode"
                    Layout.fillWidth: true
                    enabled: automatic.checked
                    text: qsTr("Also check in Code Mode")
                }
                Explanation {
                    text: qsTr("Ignored words apply to this tab until it closes or you change languages. Words you add go into the selected personal dictionary on this computer.")
                }
                ShellToolButton {
                    objectName: "resetSpellingIgnored"
                    visible: dialog.spelling.ignored > 0
                    text: qsTr("Check ignored words again")
                    onClicked: dialog.spelling.resetIgnored()
                }
            }
        }
        Explanation {
            objectName: "spellingFailure"
            visible: dialog.failed
            text: qsTr("Could not save spelling preferences. Check local storage and try again.")
            color: ShellTheme.error
        }
        RowLayout {
            ShellToolButton {
                objectName: "spellingDefaults"
                enabled: dialog.spelling.ready
                text: qsTr("Defaults")
                onClicked: {
                    automatic.checked = true;
                    code.checked = false;
                    language.currentIndex = 0;
                }
            }
            Item { Layout.fillWidth: true }
            ShellButton { text: qsTr("Cancel"); objectName: "cancelSpelling"; onClicked: dialog.reject() }
            ShellButton {
                objectName: "applySpelling"
                text: qsTr("Apply")
                enabled: dialog.spelling.ready
                highlighted: true
                onClicked: {
                    if (dialog.spelling.configure(automatic.checked, code.checked, dialog.chosen))
                        dialog.accept();
                    else
                        dialog.failed = true;
                }
            }
        }
    }
}
