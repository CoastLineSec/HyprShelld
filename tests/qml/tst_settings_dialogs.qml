import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "SettingsDialogs"
    when: windowShown

    Component {
        id: harness

        ApplicationWindow {
            id: window
            visible: true
            width: 620
            height: 480
            palette: ShellPalette {}
            property alias dialog: dialog
            property string style: "simple"
            property bool motion: true
            property int accepts: 0
            property int rejects: 0

            QtObject {
                id: preferences
                property string controlStyle: window.style
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: SettingsMetrics; property: "active"; value: true }
            Binding { target: SettingsMetrics; property: "animationsEnabled"; value: window.motion }

            Settings.SettingsDialog {
                id: dialog
                anchors.centerIn: parent
                width: 350
                title: "Remove <b>custom name</b>?"
                modal: true
                focus: true
                standardButtons: Dialog.Cancel | Dialog.Ok
                contentItem: Label { text: "Review this change." }
                onOpened: standardButton(Dialog.Cancel).forceActiveFocus(Qt.PopupFocusReason)
                onAccepted: ++window.accepts
                onRejected: ++window.rejects
            }
        }
    }

    function test_presentationRetainsFocusAndActions() {
        const window = createTemporaryObject(harness, test);
        verify(window !== null);
        window.requestActivate();
        tryCompare(window, "active", true);
        const dialog = window.dialog;
        const radii = new Set();
        for (const style of ["simple", "fluid", "structured", "precise"]) {
            window.style = style;
            dialog.open();
            verify(dialog.opened);
            tryVerify(() => dialog.standardButton(Dialog.Cancel).activeFocus);
            compare(dialog.header.textFormat, Text.PlainText);
            compare(dialog.header.Accessible.role, Accessible.Heading);
            compare(dialog.header.text, dialog.title);
            compare(dialog.header.horizontalAlignment === Text.AlignHCenter, style === "fluid");
            compare(dialog.background.color, ShellTheme.card);
            verify(dialog.background.border.width > 0);
            radii.add(dialog.background.radius);
            keyClick(Qt.Key_Escape);
            verify(!dialog.visible);
            verify(!dialog.entrance.running);
            compare(dialog.reveal, 1);
            compare(window.accepts, 0);
        }
        compare(radii.size, 4);
        compare(window.rejects, 4);
        dialog.open();
        compare(dialog.opacity, 1);
        compare(dialog.scale, 1);
        dialog.standardButton(Dialog.Ok).click();
        compare(window.accepts, 1);
        verify(!dialog.opened);
    }

    function test_closeAndSwitchDuringEntrance() {
        const window = createTemporaryObject(harness, test, { style: "fluid" });
        verify(window !== null);
        const dialog = window.dialog;
        dialog.open();
        compare(dialog.entrance.running, SettingsMetrics.motionEnabled);
        dialog.close();
        verify(!dialog.entrance.running);
        dialog.open();
        window.style = "precise";
        verify(!dialog.entrance.running);
        compare(dialog.reveal, 1);
        verify(dialog.opened);
        window.motion = false;
        window.style = "fluid";
        dialog.close();
        dialog.open();
        verify(!dialog.entrance.running);
        compare(dialog.opacity, 1);
        compare(dialog.scale, 1);
        compare(window.accepts, 0);
        compare(window.rejects, 0);
    }
}
