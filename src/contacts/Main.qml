pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root

    required property var contacts
    required property var contactPhoto
    required property var contactExchange
    required property var mailStore
    required property var mailReview
    function reviewEmail(request: var): bool { return view.reviewEmail(request); }
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: view.unsavedChanges

    title: qsTr("Contactsd")
    width: 1200
    height: 800
    minimumWidth: 400
    minimumHeight: 440
    visible: true
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    palette: ShellPalette {}

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    ContactsView {
        id: view
        anchors.fill: parent
        contacts: root.contacts
        photoTool: root.contactPhoto
        exchange: root.contactExchange
        mailStore: root.mailStore
        mailReview: root.mailReview
        lifecycleBlocked: root.lifecycleBlocked
        onCloseRequested: {
            root.confirmedClose = true;
            Qt.callLater(root.close);
        }
    }

    function requestClose(): bool {
        return confirmedClose || view.requestClose();
    }

    onClosing: close => { close.accepted = requestClose(); }
}
