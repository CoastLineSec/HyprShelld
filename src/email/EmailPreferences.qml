pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellDialog {
    id: root

    required property var preferences
    property bool lifecycleBlocked: false
    property string originalDensity: "comfortable"
    property string originalReadingPane: "right"
    property string draftDensity: "comfortable"
    property string draftReadingPane: "right"
    property bool awaitingSave: false
    readonly property bool dirty: visible
        && (draftDensity !== originalDensity || draftReadingPane !== originalReadingPane)
    readonly property var densityIds: ["comfortable", "compact"]
    readonly property var readingPaneIds: ["right", "hidden"]

    objectName: "emailPreferences"
    modal: true
    closePolicy: Popup.NoAutoClose
    title: qsTr("Emaild preferences")
    width: Math.min(460, parent ? parent.width - 24 : 460)
    height: Math.min(520, parent ? parent.height - 24 : 520)
    anchors.centerIn: parent
    padding: 20

    background: Rectangle {
        color: ShellTheme.floating
        radius: 20
        border.color: ShellTheme.outline
    }

    header: Label {
        text: root.title
        padding: 20
        bottomPadding: 8
        font.pixelSize: 22
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
    }

    function showPreferences() {
        originalDensity = preferences.density || "comfortable";
        draftDensity = originalDensity;
        originalReadingPane = preferences.readingPane || "right";
        draftReadingPane = originalReadingPane;
        awaitingSave = false;
        open();
    }

    function requestClose() {
        if (preferences.busy || awaitingSave || lifecycleBlocked)
            return;
        if (dirty)
            discardDialog.open();
        else
            close();
    }

    Connections {
        target: root.preferences
        function onSaved() {
            if (root.awaitingSave) {
                root.awaitingSave = false;
                root.close();
            }
        }
        function onSaveFailed() { root.awaitingSave = false; }
    }

    contentItem: ScrollView {
        id: scroll
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            width: scroll.availableWidth
            spacing: 14

            Label {
                Layout.fillWidth: true
                text: qsTr("Message list density")
                color: ShellTheme.onSurface
            }
            ShellComboBox {
                objectName: "emailDensity"
                Layout.fillWidth: true
                implicitHeight: 44
                model: [qsTr("Comfortable"), qsTr("Compact")]
                currentIndex: Math.max(0, root.densityIds.indexOf(root.draftDensity))
                enabled: root.preferences.available && !root.preferences.busy && !root.lifecycleBlocked
                Accessible.name: qsTr("Message list density")
                onActivated: root.draftDensity = root.densityIds[currentIndex]
            }

            Label {
                Layout.fillWidth: true
                text: qsTr("Reading pane")
                color: ShellTheme.onSurface
            }
            ShellComboBox {
                objectName: "emailReadingPane"
                Layout.fillWidth: true
                implicitHeight: 44
                model: [qsTr("Show beside the message list"), qsTr("Open messages separately")]
                currentIndex: Math.max(0, root.readingPaneIds.indexOf(root.draftReadingPane))
                enabled: root.preferences.available && !root.preferences.busy && !root.lifecycleBlocked
                Accessible.name: qsTr("Reading pane")
                onActivated: root.draftReadingPane = root.readingPaneIds[currentIndex]
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: explanation.implicitHeight + 28
                radius: 14
                color: ShellTheme.infoContainer
                border.color: ShellTheme.infoOutline

                Label {
                    id: explanation
                    anchors.fill: parent
                    anchors.margins: 14
                    text: qsTr("Account access stays in Online Accounts. These preferences only change how Emaild is presented on this computer.")
                    textFormat: Text.PlainText
                    wrapMode: Text.WordWrap
                    color: ShellTheme.infoContainerForeground
                    font.pixelSize: 12
                }
            }
        }
    }

    footer: ColumnLayout {
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 20
            Layout.rightMargin: 20
            visible: text.length > 0
            text: root.preferences.errorMessage || (!root.preferences.available
                ? qsTr("Preferences are unavailable. Your choices have not been saved.") : "")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: ShellTheme.error
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Item { Layout.fillWidth: true }
            EmailButton {
                objectName: "emailPreferencesCancel"
                text: qsTr("Cancel")
                enabled: !root.preferences.busy && !root.awaitingSave && !root.lifecycleBlocked
                onClicked: root.requestClose()
            }
            EmailButton {
                objectName: "emailPreferencesSave"
                text: root.awaitingSave ? qsTr("Saving…") : qsTr("Save")
                highlighted: true
                enabled: root.preferences.available && !root.preferences.busy
                    && !root.awaitingSave && root.dirty && !root.lifecycleBlocked
                onClicked: {
                    root.awaitingSave = true;
                    root.preferences.save(root.draftDensity, root.draftReadingPane);
                }
            }
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible && !discardDialog.visible
        onActivated: root.requestClose()
    }

    ShellDialog {
        id: discardDialog
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 24)
        title: qsTr("Discard preference changes?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: root.close()
    }
}
