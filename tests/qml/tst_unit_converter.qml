pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    name: "UnitConverterPanelControls"
    when: windowShown

    Component {
        id: fixture
        Window {
            visible: true
            width: 352
            height: 300
            property alias panel: panel
            property alias service: backend

            QtObject {
                id: backend
                property string status: "idle"
                property int resultMilli: 0
                property var lastCall: []
                function convert(instance, digest, direction, value) {
                    lastCall = [instance, digest, direction, value];
                    status = "waiting";
                }
                function clear() { status = "idle"; resultMilli = 0; }
            }
            UnitConverterPanel {
                id: panel
                anchors.fill: parent
                foreground: true
                instanceId: "instance"
                planDigest: "digest"
                numberLocale: Qt.locale("en_US")
                request: backend
            }
        }
    }

    function test_submitAndClear() {
        const w = createTemporaryObject(fixture, null);
        const field = findChild(w.panel, "converterInput");
        const button = findChild(w.panel, "converterSubmit");
        const result = findChild(w.panel, "converterResult");
        const direction = findChild(w.panel, "converterDirection");
        verify(!button.enabled);
        field.text = "-40";
        verify(button.enabled);
        field.accepted();
        compare(w.service.lastCall, ["instance", "digest", "c-to-f", -40000]);
        verify(!button.enabled);
        w.service.resultMilli = -40000;
        w.service.status = "result";
        compare(result.text, "-40 °F");
        direction.currentIndex = 1;
        compare(result.text, "");
        compare(field.text, "-40");
        w.panel.numberLocale = Qt.locale("de_DE");
        field.text = "33,125";
        verify(button.enabled);
        button.click();
        compare(w.service.lastCall, ["instance", "digest", "f-to-c", 33125]);
        w.service.resultMilli = 625;
        w.service.status = "result";
        compare(result.text, "0,625 °C");
        findChild(w.panel, "converterClear").click();
        compare(result.text, "");
        compare(field.text, "");
        verify(!button.enabled);
    }

    function test_boundariesAndInactivePanel() {
        const w = createTemporaryObject(fixture, null);
        const field = findChild(w.panel, "converterInput");
        const button = findChild(w.panel, "converterSubmit");
        const result = findChild(w.panel, "converterResult");
        for (const invalid of ["100000.001", "-100001", "4.1234", "1e5", "abc"]) {
            field.text = invalid;
            verify(!button.enabled, invalid);
            verify(result.text.length > 0);
        }
        for (const valid of ["0", "-100000", "100000", "0.001"]) {
            field.text = valid;
            verify(button.enabled, valid);
        }
        button.click();
        w.panel.foreground = false;
        compare(w.service.status, "idle");
        compare(field.text, "");
        verify(!button.enabled);
        w.panel.foreground = true;
        field.text = "19";
        button.click();
        w.panel.planDigest = "newPlan";
        compare(w.service.status, "idle");
        compare(field.text, "");
        field.text = "15";
        w.panel.instanceId = "replacement";
        compare(field.text, "");
    }
}
