pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

FocusScope {
    id: root

    required property PrivacyIndicatorButton trigger
    property var desktopEntries: []
    property var iconResolver: null
    readonly property color tone: trigger?.tone ?? ShellTheme.onSurfaceMuted
    readonly property list<string> applications: trigger?.applications ?? []
    signal dismissRequested()

    // IDs disambiguate apps with the same name. Only a local desktop entry
    // supplies an icon, never a path or URL taken from a stream label.
    function desktopEntry(key: string): var {
        if (!key)
            return null;
        const byId = desktopEntries.find(entry => entry.id === key);
        if (byId)
            return byId;
        const matches = desktopEntries.filter(entry => entry.name === key);
        return matches.length === 1 ? matches[0] : null;
    }

    objectName: "privacyIndicatorPanel"
    implicitWidth: 326
    implicitHeight: rows.y + rows.count * rows.rowHeight + Math.max(0, rows.count - 1) * rows.spacing + 14
    clip: true
    focus: true
    Keys.onEscapePressed: dismissRequested()
    Keys.onBackPressed: dismissRequested()

    RowLayout {
        id: panelHeading
        x: 14
        y: 14
        width: Math.max(0, parent.width - 28)
        spacing: 10
        Rectangle {
            Layout.preferredWidth: 34
            Layout.preferredHeight: 34
            color: ShellTheme.overlay(root.tone, 0.15, ShellTheme.card)
            radius: ControlMetrics.fieldRadius
            PrivacyIndicatorIcon {
                anchors.centerIn: parent
                ink: root.tone
                resource: root.trigger?.resource ?? "screen"
                warning: root.trigger?.unavailable ?? true
            }
        }
        BarPanelHeading {
            compact: true
            text: root.trigger?.text ?? qsTr("Privacy Indicator")
        }
        ShellButton {
            id: dismiss
            objectName: "privacyDismiss"
            Layout.preferredWidth: 32
            Layout.preferredHeight: 32
            flat: true
            focus: true
            Accessible.name: qsTr("Close privacy details")
            KeyNavigation.down: rows.count ? rows : null
            contentItem: Text {
                text: "×"
                color: ShellTheme.onSurface
                font.family: ShellTheme.fontFamily
                font.pixelSize: 20
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                Accessible.ignored: true
            }
            onClicked: root.dismissRequested()
        }
    }

    Text {
        id: summary
        objectName: "privacyStatus"
        x: 14
        y: panelHeading.y + panelHeading.height + ControlMetrics.panelGap + 4
        width: panelHeading.width
        text: {
            if (!root.trigger || (!root.trigger.devicesAvailable && !root.trigger.available)) {
                return root.trigger?.capturing
                    ? qsTr("In use now. Some activity may be missing. Microphone and camera status is unavailable.")
                    : qsTr("Screen, microphone and camera status is unavailable. Some activity may be missing.");
            }
            return root.trigger.unavailable
                ? qsTr("Screen capture status is unavailable. Some activity may be missing.")
                : root.trigger.status;
        }
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        font.pixelSize: 13
        wrapMode: Text.Wrap
        color: ShellTheme.onSurfaceMuted
    }

    ListView {
        id: rows
        readonly property int rowHeight: 68
        objectName: "privacyApplications"
        x: 14
        y: summary.y + summary.height + (count ? ControlMetrics.panelGap : 0)
        width: panelHeading.width
        height: Math.max(0, root.height - y - 14)
        clip: true
        spacing: 5
        model: root.applications
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        activeFocusOnTab: count > 0
        ScrollBar.vertical: ShellScrollBar { id: scroll }
        onCountChanged: if (!count && activeFocus) dismiss.forceActiveFocus(Qt.TabFocusReason)
        delegate: BarPanelCard {
            id: card
            required property string modelData
            required property int index
            readonly property var entry: root.desktopEntry(modelData)
            readonly property string name: entry?.name || modelData || qsTr("App unavailable")
            readonly property bool showId: entry?.id === modelData && name !== modelData
            objectName: "privacyApplication-" + index
            width: Math.max(0, rows.width - (scroll.visible ? scroll.width : 0))
            height: rows.rowHeight
            color: ShellTheme.overlay(ShellTheme.onSurface, 0.06, ShellTheme.card)
            focused: rows.activeFocus && ListView.isCurrentItem
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.description: detail.text

            RowLayout {
                anchors.fill: parent
                anchors.margins: 12
                spacing: 11
                Item {
                    Layout.preferredWidth: 36
                    Layout.preferredHeight: 36
                    Image {
                        id: icon
                        anchors.fill: parent
                        sourceSize: Qt.size(36, 36)
                        fillMode: Image.PreserveAspectFit
                        source: card.entry?.icon && root.iconResolver ? root.iconResolver(card.entry.icon) : ""
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: ControlMetrics.fieldRadius
                        color: ShellTheme.track
                        visible: icon.status !== Image.Ready
                        Text {
                            anchors.centerIn: parent
                            text: card.modelData ? Array.from(card.name)[0] : "?"
                            textFormat: Text.PlainText
                            font.family: ShellTheme.fontFamily
                            font.pixelSize: 18
                            color: ShellTheme.onSurface
                            Accessible.ignored: true
                        }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.minimumWidth: 0
                    spacing: 2
                    Text {
                        objectName: "privacyAppName-" + card.index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: card.name
                        textFormat: Text.PlainText
                        font.family: ShellTheme.fontFamily
                        font.pixelSize: 15
                        font.weight: Font.DemiBold
                        color: ShellTheme.onSurface
                        elide: Text.ElideRight
                        Accessible.ignored: true
                    }
                    Text {
                        id: detail
                        objectName: "privacyAppDetail-" + card.index
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: card.showId ? card.modelData
                            : root.trigger?.resource === "microphone" ? qsTr("Using your microphone")
                            : root.trigger?.resource === "camera" ? qsTr("Using your camera")
                            : card.modelData ? qsTr("Capturing your screen") : qsTr("Screen capture detected")
                        textFormat: Text.PlainText
                        font.family: ShellTheme.fontFamily
                        font.pixelSize: 13
                        color: ShellTheme.onSurfaceMuted
                        elide: card.showId ? Text.ElideMiddle : Text.ElideRight
                        Accessible.ignored: true
                    }
                }
                Rectangle {
                    Layout.preferredWidth: 7
                    Layout.preferredHeight: 7
                    radius: 3.5
                    color: root.tone
                }
            }
        }
    }
}
