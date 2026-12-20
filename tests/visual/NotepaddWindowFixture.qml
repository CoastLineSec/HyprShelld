pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import "../../src/notepadd" as Notepadd

ApplicationWindow {
    id: window
    required property var tabs
    property string style: "fluid"
    property string mode: "dark"
    property bool finished: false
    width: 890
    height: 536
    visible: true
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
    Notepadd.EditorView {
        id: view
        objectName: "view"
        anchors.fill: parent
        tabs: window.tabs
        onCloseRequested: window.finished = true
    }
    onClosing: event => { event.accepted = view.requestClose(); }
}
