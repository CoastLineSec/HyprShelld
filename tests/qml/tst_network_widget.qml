pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "NetworkWidget"
    when: windowShown

    Component {
        id: fixture
        Window {
            visible: true
            width: 300
            height: 216
            property alias source: source
            property alias button: button
            property alias panel: panel
            QtObject {
                id: source
                property string kind: "wifi"
                property string connectionName: "<i>Guest Wi-Fi</i>"
                property string interfaceName: "wlan0"
                property int strength: 73
            }
            NetworkButton { id: button; network: source }
            NetworkPanel {
                id: panel
                anchors { top: button.bottom; left: parent.left; right: parent.right; bottom: parent.bottom }
                network: source
            }
        }
    }
    function visibleText(item, text) {
        if (!item.visible) return false;
        if (item.text === text) return true;
        return item.children.some(child => visibleText(child, text));
    }
    function test_connectionChanges() {
        const w = createTemporaryObject(fixture, null);
        const name = findChild(w.panel, "networkConnectionName");
        verify(w.button.summary.includes("Wi-Fi"));
        compare(name.textFormat, Text.PlainText);
        compare(name.text, "<i>Guest Wi-Fi</i>");
        verify(visibleText(w.panel, "wlan0"));
        verify(visibleText(w.panel, "73%"));
        const iconPath = findChild(w.button, "networkGlyphPath");
        verify(iconPath);
        w.source.strength = 0;
        verify(visibleText(w.panel, "0%"));
        const weakPath = iconPath.path;
        w.source.strength = -1;
        verify(iconPath.path !== weakPath);
        verify(!visibleText(w.panel, "Signal strength"));
        w.source.kind = "ethernet";
        w.source.connectionName = "Office";
        w.source.interfaceName = "enp3s0";
        verify(w.button.summary.includes("Ethernet"));
        compare(name.text, "Office");
        verify(visibleText(w.panel, "enp3s0"));
        w.source.kind = "other";
        verify(visibleText(w.panel, "Connected"));
        for (const [kind, label] of [["disconnected", "Disconnected"], ["unavailable", "Network status unavailable"]]) {
            w.source.kind = kind;
            compare(w.button.summary, label);
            verify(visibleText(w.panel, label));
            verify(!visibleText(w.panel, "Office"));
            verify(!visibleText(w.panel, "enp3s0"));
            verify(!visibleText(w.panel, "Interface"));
        }
    }
    function test_buttonOnEveryEdge() {
        const w = createTemporaryObject(fixture, null);
        const b = w.button;
        let clicks = 0;
        b.clicked.connect(() => clicks++);
        for (const edge of ["top", "left", "right", "bottom"]) {
            b.edge = edge;
            compare(b.implicitWidth, b.implicitHeight);
            compare(b.Accessible.name, "Network");
        }
        b.forceActiveFocus();
        tryCompare(b, "activeFocus", true);
        keyClick(Qt.Key_Return);
        compare(clicks, 1);
        keyClick(Qt.Key_Space);
        compare(clicks, 2);
        b.enabled = false;
        compare(b.Accessible.description, "");
    }
}
