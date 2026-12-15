pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "KeyboardLayoutPreview"
    when: windowShown

    readonly property var sample: ({
        name: "German",
        keys: {
            AE01: {base: "1", shift: "!"},
            AD06: {base: "z", shift: "Z"},
            AC11: {base: "ä", shift: "Ä"},
            LSGT: {base: "<", shift: ">"},
            SPCE: {base: " ", shift: " "}
        }
    })

    Component {
        id: fixture
        Window {
            visible: true
            width: 480
            height: diagram.implicitHeight
            property alias preview: diagram

            Settings.KeyboardLayoutPreview {
                id: diagram
                width: parent.width
                preview: testCase.sample
            }
        }
    }

    function key(diagram, code) {
        const cap = findChild(diagram, "keyboardPreviewKey-" + code);
        verify(cap && cap.visible, code);
        return cap;
    }

    function test_legends() {
        const diagram = createTemporaryObject(fixture, testCase).preview;
        verify(diagram.Accessible.name.includes("German"));
        const letter = key(diagram, "AD06");
        compare(findChild(letter, "baseLegend").text, "Z");
        verify(!findChild(letter, "shiftLegend").visible);
        compare(findChild(key(diagram, "AC11"), "baseLegend").text, "Ä");
        const number = key(diagram, "AE01");
        compare(findChild(number, "baseLegend").text, "1");
        verify(findChild(number, "shiftLegend").visible);
        compare(findChild(number, "shiftLegend").text, "!");
        verify(number.Accessible.name.includes("Shift !"));
        compare(findChild(key(diagram, "LSGT"), "baseLegend").text, "<");
        compare(key(diagram, "SPCE").Accessible.name, "Space");

        diagram.preview = {name: "Arabic", keys: {AD06: {base: "غ", shift: "إ"}}};
        compare(findChild(letter, "baseLegend").text, "غ");
        const upper = findChild(letter, "shiftLegend");
        verify(upper.visible);
        compare(upper.text, "إ");
        compare(upper.effectiveHorizontalAlignment, Text.AlignLeft);
    }

    function test_unavailableAndRecovery() {
        const diagram = createTemporaryObject(fixture, testCase).preview;
        const message = findChild(diagram, "keyboardPreviewMessage");
        verify(!message.visible);
        diagram.preview = {keys: {}, error: "Unknown <layout>"};
        verify(message.visible);
        compare(message.textFormat, Text.PlainText);
        compare(message.text, "Unknown <layout>");
        verify(!findChild(diagram, "keyboardPreviewKey-AE01"));
        diagram.preview = null;
        verify(message.visible && message.text.length > 0);
        diagram.preview = sample;
        verify(!message.visible);
        key(diagram, "AE01");
    }

    function test_geometry_data() {
        return [330, 480, 740].map(size => ({tag: String(size), size}));
    }

    function test_geometry(data) {
        const view = createTemporaryObject(fixture, testCase, {width: data.size});
        const diagram = view.preview;
        tryCompare(diagram, "width", data.size);
        compare(diagram.positions.length, 62);
        let right = 0;
        let bottom = 0;
        let row = -1;
        for (const position of diagram.positions) {
            const cap = key(diagram, position.code);
            if (row !== position.row) {
                verify(cap.y > bottom);
                row = position.row;
                right = 0;
            }
            verify(cap.x > right && cap.width > 0 && cap.height > 0, cap.code);
            right = cap.x + cap.width;
            bottom = cap.y + cap.height;
            verify(right <= diagram.width && bottom <= diagram.implicitHeight, cap.code);
        }
    }
}
