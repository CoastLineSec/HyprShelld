pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.Client
import HyprShelld.UI

ApplicationWindow {
    id: root

    required property var mail
    property var contactBook: null
    required property var preferences
    property bool htmlAvailable: false
    property bool lifecycleBlocked: false
    property bool confirmedClose: false
    readonly property bool unsavedChanges: view.unsavedChanges

    width: 1240
    height: 820
    minimumWidth: 480
    minimumHeight: 480
    visible: true
    title: qsTr("Emaild")
    flags: Qt.Window | Qt.FramelessWindowHint
    color: ShellTheme.canvas
    font.family: ShellTheme.fontFamily
    LayoutMirroring.enabled: Application.layoutDirection === Qt.RightToLeft
    LayoutMirroring.childrenInherit: true
    palette: ShellPalette {}

    Binding { target: ShellTheme; property: "appearanceProvider"; value: ConfigClient }
    Binding { target: ShellTheme; property: "paletteProvider"; value: ColorClient }
    Binding { target: ShellTime; property: "preferenceProvider"; value: ConfigClient }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding {
        target: ControlMetrics
        property: "animationsEnabled"
        value: CompositorClient.appearanceValues["hyprland.animations.enabled"] !== false
    }

    EmailView {
        id: view
        anchors.fill: parent
        mail: root.mail
        contactBook: root.contactBook
        htmlAvailable: root.htmlAvailable
        preferences: root.preferences
        lifecycleBlocked: root.lifecycleBlocked
        onCloseRequested: {
            root.confirmedClose = true;
            // A clean draft can finish synchronously inside onClosing.
            Qt.callLater(root.close);
        }
    }

    function openMailto(fields: var): bool {
        return !confirmedClose && view.openMailto(fields);
    }

    function openCalendarMail(key: string): bool {
        return !confirmedClose && view.openCalendarMail(key);
    }

    function shareContact(bytes: var): bool {
        return !confirmedClose && view.openMailto({contact: bytes});
    }

    function openMessage(file: url): bool {
        return view.openMessage(file);
    }

    onClosing: close => { close.accepted = confirmedClose || view.requestClose(); }
}
