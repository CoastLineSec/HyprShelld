pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import HyprShelld.UI

Rectangle {
    id: card

    required property var settings
    property bool pending: false
    property bool failed: false
    readonly property var values: ["ask", "apple", "google"]
    implicitHeight: layout.implicitHeight + 28
    radius: ControlMetrics.menuRadius
    color: ShellTheme.card
    border.color: ShellTheme.outline
    border.width: ControlMetrics.borderWidth

    function focusProvider() {
        (provider.enabled ? provider : heading).forceActiveFocus(Qt.ShortcutFocusReason);
    }

    Connections {
        target: card.settings
        function onMapProviderSaveFinished(ok) {
            if (card.pending) {
                card.pending = false;
                card.failed = !ok;
            }
        }
    }

    ColumnLayout {
        id: layout
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.margins: 14
        spacing: 9

        Label {
            id: heading
            text: qsTr("Maps")
            font.weight: Font.DemiBold
            color: ShellTheme.onSurface
            Accessible.role: Accessible.Heading
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: ShellTheme.onSurfaceMuted
            text: qsTr("Choose where Contacts, Calendar and Email open addresses and directions. Only the destination you open goes to the provider.")
        }
        ShellChoice {
            id: provider
            objectName: "mapProvider"
            Layout.fillWidth: true
            Accessible.name: qsTr("Map provider")
            model: [qsTr("Ask on use"), qsTr("Apple Maps"), qsTr("Google Maps")]
            currentIndex: Math.max(0, card.values.indexOf(card.settings.mapProvider))
            enabled: card.settings.mapProviderSupported && !card.settings.busy && !card.pending
            onActivated: index => {
                if (!enabled || !card.values[index])
                    return;
                card.failed = false;
                card.pending = true;
                if (index === 0)
                    card.settings.resetMapProvider();
                else
                    card.settings.setMapProvider(card.values[index]);
            }
        }
        Label {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            color: ShellTheme.onSurface
            visible: card.failed || !card.settings.mapProviderSupported
            text: card.failed ? qsTr("Could not save the map provider. Check the current choice and try again.")
                : qsTr("Map preferences are unavailable.")
        }
    }
}
