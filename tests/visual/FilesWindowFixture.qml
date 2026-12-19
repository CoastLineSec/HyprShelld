pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "../../src/files" as Files

ApplicationWindow {
    id: window
    required property var files
    required property var opener
    required property var recovery
    required property var library
    required property var details
    required property var actions
    required property var transfers
    property string style: "fluid"
    property string mode: "light"

    visible: true
    width: 1040
    height: 598
    font.family: ShellTheme.fontFamily
    color: ShellTheme.canvas
    palette: ShellPalette {}

    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding { target: ControlMetrics; property: "animationsEnabled"; value: false }
    Binding { target: ShellTheme; property: "previewMode"; value: window.mode }
    Binding {
        target: ShellTheme
        property: "appearanceProvider"
        value: ({controlStyle: window.style, appearanceMode: window.mode, appearanceAutomationSource: "desktop",
                 scheduledAppearanceMode: ""})
    }

    Files.SecretFolderDialog {
        accessibleSession: true
        vault: QtObject {
            objectName: "testVault"
            property string state: "absent"
            property bool busy: false
            property string error: ""
            property bool tpmAvailable: true
            property bool hardware: false
            property bool available: true
            property var items: state === "open" ? [{name: "Insurance.pdf", size: 122402},
                                                   {name: "Tax documents.pdf", size: 86273}] : []
            signal completed(string operation)
            signal clearSensitiveFields()
            signal changed()
            function refresh() {}
            function forgetRecovery() {}
            function generateRecovery() { return "fixture-only"; }
            function lock() {
                state = "pending";
                clearSensitiveFields();
            }
        }
    }

    Files.FilesView {
        id: view
        objectName: "filesView"
        anchors.fill: parent
        files: window.files
        opener: window.opener
        recovery: window.recovery
        library: window.library
        details: window.details
        actions: window.actions
        transfers: window.transfers
    }
}
