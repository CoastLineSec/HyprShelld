pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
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
    height: Math.min(parent ? parent.height - 24 : 520,
        implicitHeaderHeight + implicitFooterHeight + topPadding + bottomPadding + fields.implicitHeight + 8)
    anchors.centerIn: parent
    readonly property bool confirmingDiscard: discardDialog.visible
    readonly property bool editable: preferences.available && !preferences.busy && !awaitingSave && !lifecycleBlocked
    readonly property string savedDensity: preferences.density
    readonly property string savedPane: preferences.readingPane
    onSavedDensityChanged: Qt.callLater(refreshChoices)
    onSavedPaneChanged: Qt.callLater(refreshChoices)
    onEditableChanged: if (editable) Qt.callLater(refreshChoices)

    function refreshChoices() {
        if (!visible || !editable)
            return;
        // Preserve pending edits across a reconnect. Untouched fields should
        // follow any changes made while this dialog was open.
        if (draftDensity === originalDensity)
            draftDensity = preferences.density;
        if (draftReadingPane === originalReadingPane)
            draftReadingPane = preferences.readingPane;
        originalDensity = preferences.density;
        originalReadingPane = preferences.readingPane;
    }

    function showPreferences() {
        if (visible || !editable)
            return;
        originalDensity = preferences.density || "comfortable";
        draftDensity = originalDensity;
        originalReadingPane = preferences.readingPane || "right";
        draftReadingPane = originalReadingPane;
        awaitingSave = false;
        open();
        const viewport = scroll.contentItem as Flickable;
        if (viewport) viewport.contentY = viewport.originY;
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

    contentItem: ShellScrollView {
        stableGutter: true
        revealFocus: true
        id: scroll
        clip: true
        contentWidth: availableWidth
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff

        ColumnLayout {
            id: fields
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 4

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
                enabled: root.editable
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
                enabled: root.editable
                Accessible.name: qsTr("Reading pane")
                onActivated: root.draftReadingPane = root.readingPaneIds[currentIndex]
            }

            Rectangle {
                Layout.fillWidth: true
                implicitHeight: explanation.implicitHeight + 28
                radius: ControlMetrics.fieldRadius
                color: ShellTheme.infoContainer
                border.color: ShellTheme.infoOutline

                Label {
                    id: explanation
                    anchors.fill: parent
                    anchors.margins: 14
                    text: qsTr("Compact hides message previews. In a narrow window, messages always open on their own page.")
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
            wrapMode: Text.Wrap
            maximumLineCount: 4
            elide: Text.ElideRight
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
                enabled: root.editable && root.dirty
                onClicked: {
                    root.awaitingSave = true;
                    root.preferences.save(root.draftDensity, root.draftReadingPane);
                }
            }
        }
    }

    Shortcut {
        sequence: "Escape"
        enabled: root.visible && !root.lifecycleBlocked && !discardDialog.visible
        onActivated: root.requestClose()
    }

    ShellAppDialog {
        id: discardDialog
        objectName: "emailDiscardPreferences"
        parent: root.parent
        anchors.centerIn: parent
        width: Math.min(360, parent.width - 24)
        title: qsTr("Discard preference changes?")
        modal: true
        closePolicy: Popup.CloseOnEscape
        standardButtons: Dialog.Cancel | Dialog.Discard
        onDiscarded: if (!root.lifecycleBlocked && !root.awaitingSave) root.close()
    }
}
