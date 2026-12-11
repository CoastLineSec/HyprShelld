pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellDialog {
    id: root
    required property var preferences
    property bool lifecycleBlocked: false
    property bool mirroredLayout: false
    property string draftWeekStart: "follow-region"
    property string draftView: "month"
    property string originalView: "month"
    property int draftDuration: 60
    property string originalWeekStart: "follow-region"
    property int originalDuration: 60
    property bool awaitingSave: false
    readonly property bool dirty: visible && (draftWeekStart !== originalWeekStart || draftDuration !== originalDuration || draftView !== originalView)
    readonly property var viewIds: ["month", "week", "day", "agenda"]
    readonly property var weekIds: ["follow-region", "monday", "sunday"]
    readonly property var durations: [30, 60, 90, 120]
    objectName: "calendarPreferences"
    modal: true
    closePolicy: Popup.NoAutoClose
    title: qsTr("Calendard preferences")
    width: Math.min(460, parent ? parent.width - 24 : 460)
    height: Math.min(620, parent ? parent.height - 24 : 620)
    anchors.centerIn: parent
    padding: 20
    background: Rectangle { color: ShellTheme.floating; radius: 20; border.color: ShellTheme.outline }
    header: Label {
        text: root.title
        padding: 20
        bottomPadding: 8
        font.pixelSize: 22
        font.weight: Font.DemiBold
        color: ShellTheme.onSurface
        horizontalAlignment: root.mirroredLayout ? Text.AlignRight : Text.AlignLeft
    }

    function showPreferences() {
        originalView = preferences.defaultView || "month";
        draftView = originalView;
        originalWeekStart = preferences.weekStart;
        originalDuration = preferences.defaultDurationMinutes;
        draftWeekStart = originalWeekStart;
        draftDuration = originalDuration;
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
        LayoutMirroring.enabled: root.mirroredLayout
        LayoutMirroring.childrenInherit: true
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: 12
            Label { text: qsTr("Default view"); color: ShellTheme.onSurface }
            ShellComboBox {
                objectName: "calendarDefaultView"
                Layout.fillWidth: true
                implicitHeight: 44
                model: [qsTr("Month"), qsTr("Week"), qsTr("Day"), qsTr("Agenda")]
                currentIndex: root.viewIds.indexOf(root.draftView)
                enabled: root.preferences.available && !root.preferences.busy && !root.lifecycleBlocked
                Accessible.name: qsTr("Default calendar view")
                onActivated: root.draftView = root.viewIds[currentIndex]
            }
            Label { text: qsTr("Week starts on"); color: ShellTheme.onSurface }
            ShellComboBox {
                objectName: "calendarWeekStart"
                Layout.fillWidth: true
                implicitHeight: 44
                model: [qsTr("Follow region"), qsTr("Monday"), qsTr("Sunday")]
                currentIndex: root.weekIds.indexOf(root.draftWeekStart)
                enabled: root.preferences.available && !root.preferences.busy && !root.lifecycleBlocked
                Accessible.name: qsTr("Week starts on")
                onActivated: root.draftWeekStart = root.weekIds[currentIndex]
            }
            Label { text: qsTr("Default event length"); color: ShellTheme.onSurface }
            ShellComboBox {
                objectName: "calendarDefaultDuration"
                Layout.fillWidth: true
                implicitHeight: 44
                model: root.durations.map(value => qsTr("%1 minutes").arg(value))
                currentIndex: root.durations.indexOf(root.draftDuration)
                enabled: root.preferences.available && !root.preferences.busy && !root.lifecycleBlocked
                Accessible.name: qsTr("Default event length")
                onActivated: root.draftDuration = root.durations[currentIndex]
            }
            Label {
                Layout.fillWidth: true
                text: qsTr("Colors, fonts and time format are shared with your desktop. Change them in HyprShelld Settings.")
                wrapMode: Text.WordWrap
                color: ShellTheme.onSurfaceMuted
                font.pixelSize: 12
            }
            CalendarButton {
                objectName: "calendarOpenTimeSettings"
                text: qsTr("Open Time settings")
                implicitHeight: 44
                enabled: !root.lifecycleBlocked
                onClicked: root.preferences.openTimeSettings()
            }
            CalendarButton {
                objectName: "calendarResetPreferences"
                text: qsTr("Restore defaults")
                implicitHeight: 44
                enabled: root.preferences.available && !root.preferences.busy && !root.lifecycleBlocked
                onClicked: { root.draftWeekStart = "follow-region"; root.draftDuration = 60; root.draftView = "month"; }
            }
        }
    }
    footer: ColumnLayout {
        LayoutMirroring.enabled: root.mirroredLayout
        LayoutMirroring.childrenInherit: true
        Label {
            Layout.fillWidth: true
            Layout.leftMargin: 20; Layout.rightMargin: 20
            visible: text.length > 0
            text: root.preferences.errorMessage || (!root.preferences.available ? qsTr("Preferences are unavailable. Your changes have not been saved.") : "")
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: ShellTheme.error
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: 16
            Item { Layout.fillWidth: true }
            CalendarButton {
                objectName: "calendarPreferencesCancel"
                text: qsTr("Cancel")
                implicitHeight: 44
                enabled: !root.preferences.busy && !root.awaitingSave && !root.lifecycleBlocked
                onClicked: root.requestClose()
            }
            CalendarButton {
                objectName: "calendarPreferencesSave"
                text: root.awaitingSave ? qsTr("Saving…") : qsTr("Save")
                highlighted: true
                implicitHeight: 44
                enabled: root.preferences.available && !root.preferences.busy && !root.awaitingSave && root.dirty && !root.lifecycleBlocked
                onClicked: {
                    root.awaitingSave = true;
                    root.preferences.save(root.draftWeekStart, root.draftDuration, root.draftView);
                }
            }
        }
    }
    Shortcut { sequence: "Escape"; enabled: root.visible && !discardDialog.visible; onActivated: root.requestClose() }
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
