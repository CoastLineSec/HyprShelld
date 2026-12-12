import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    name: "NetworkTraffic"
    when: windowShown

    QtObject {
        id: fixture
        property bool available: true
        property string status: ""
        property real down: 1250
        property real up: 500
        property var samples: []
        property var history: []
        property var interfaces: ["enp1"]
        property bool busy: false
        property bool recordingEnabled: false
        property bool recordingRunning: false
        property string error: ""
        property int clears: 0
        function setRecording(value) { recordingEnabled = value; recordingRunning = value; }
        function clearHistory() { clears++; }
    }
    Component {
        id: panel
        NetworkTrafficPanel { metrics: fixture; width: 400 }
    }
    Component {
        id: face
        NetworkButton { metrics: fixture; network: ({kind: "ethernet", interfaceName: "enp1", connectionName: "Office"}) }
    }
    function test_widgetOptions() {
        const p = createTemporaryObject(panel, this);
        verify(!p.visible);
        p.displaySettings = { showTraffic: true, unit: "bits" };
        compare(p.live, true);
        compare(p.retained, false);
        compare(p.bits, true);
        p.displaySettings = { showUsage: true };
        compare(p.live, false);
        compare(p.retained, true);
        const button = createTemporaryObject(face, this);
        compare(button.implicitWidth, 40);
        button.displaySettings = {face: "rates", layout: "inline", unit: "bits"};
        verify(button.rateText.includes("kbit/s"));
        verify(button.implicitWidth > 40);
        button.edge = "left";
        compare(button.stacked, true);
        verify(button.implicitHeight > 40);
        button.displaySettings = {face: "graph", stackAlignment: "right"};
        verify(button.graph);
        verify(button.hasReadout);
    }
    function test_recordingAndClear() {
        const p = createTemporaryObject(panel, this, {settingsPage: true});
        verify(p.live && p.retained);
        findChild(p, "recordUsage").clicked();
        compare(fixture.recordingEnabled, true);
        findChild(p, "clearUsage").clicked();
        compare(p.clearPending, true);
        compare(fixture.clears, 0);
        findChild(p, "confirmUsageClear").clicked();
        compare(fixture.clears, 1);
        compare(p.clearPending, false);
    }
}
