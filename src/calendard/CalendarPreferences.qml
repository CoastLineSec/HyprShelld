pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

ShellAppDialog {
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
    component FieldLabel: Label {
        Layout.fillWidth: true
        color: ControlMetrics.highContrast || ControlMetrics.simple ? ShellTheme.onSurface
            : ControlMetrics.structured ? ShellTheme.accentText : ShellTheme.onSurfaceMuted
        font.pixelSize: ControlMetrics.precise ? 12 : 13
        font.weight: ControlMetrics.structured ? Font.DemiBold : Font.Medium
        wrapMode: Text.Wrap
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
        const viewport = scroll.contentItem as Flickable;
        viewport.contentY = viewport.originY;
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
        id: scroll
        revealFocus: true
        stableGutter: true
        ScrollBar.horizontal.policy: ScrollBar.AlwaysOff
        LayoutMirroring.enabled: root.mirroredLayout
        LayoutMirroring.childrenInherit: true
        clip: true
        contentWidth: availableWidth
        ColumnLayout {
            width: scroll.availableWidth
            spacing: ControlMetrics.panelGap + 2
            FieldLabel { text: qsTr("Default view") }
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
            FieldLabel { text: qsTr("Week starts on") }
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
            FieldLabel { text: qsTr("Default event length") }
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
                wrapMode: Text.Wrap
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
            Layout.leftMargin: root.padding; Layout.rightMargin: root.padding
            visible: text.length > 0
            text: root.preferences.errorMessage || (!root.preferences.available ? qsTr("Preferences are unavailable. Your changes have not been saved.") : "")
            textFormat: Text.PlainText
            wrapMode: Text.Wrap
            maximumLineCount: 3
            elide: Text.ElideRight
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
            color: ShellTheme.error
        }
        RowLayout {
            Layout.fillWidth: true
            Layout.margins: root.padding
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
    ShellAppDialog {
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
