pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI
import "../../src/bard" as Bard

TestCase {
    id: testCase
    name: "ScratchPadWidget"
    when: windowShown

    Component {
        id: memoryPad
        QtObject {
            property string text: ""
            readonly property bool hasText: text.length > 0
            property string revision: "1"
            property bool pending: false
            property bool conflict: false
            property string error: ""
            property bool writable: true
            property int edits: 0
            property var editor
            property var launches: []
            signal launchFinished(bool ok)

            function refresh() {}
            function editDocument(source) {
                testCase.compare(source, editor.textDocument);
                ++edits;
                pending = true;
                text = editor.text;
            }
            function flush() {
                if (!writable || conflict) {
                    error = "Cannot save";
                    return false;
                }
                if (pending)
                    revision = String(Number(revision) + 1);
                pending = false;
                error = "";
                return true;
            }
            function clear(expected) {
                if (expected !== revision) {
                    error = "Note changed";
                    return false;
                }
                text = "";
                return true;
            }
            function reload() {
                pending = false;
                conflict = false;
                error = "";
                text = "External copy";
            }
            function openEditor(saveAs) {
                if (!flush())
                    return false;
                launches.push(saveAs);
                return true;
            }
        }
    }

    Component {
        id: output
        ApplicationWindow {
            id: window
            width: 520
            height: 470
            visible: true
            required property var pad
            property string style: "simple"
            property alias button: trigger
            property alias popout: popout
            property alias guard: guard
            property bool unlocked: true
            property bool motion: false

            QtObject {
                id: preferences
                property string controlStyle: window.style
                property string appearanceMode: "dark"
                property string appearanceAutomationSource: "desktop"
                property string scheduledAppearanceMode: ""
                property bool available: false
            }
            Binding { target: ShellTheme; property: "appearanceProvider"; value: preferences }
            Binding { target: ControlMetrics; property: "active"; value: true }
            Binding { target: ControlMetrics; property: "animationsEnabled"; value: window.motion }

            ScratchPadButton {
                id: trigger
                x: 240
                enabled: window.unlocked
                hasText: enabled && window.pad.hasText
                selected: popout.requestedOpen
                onClicked: popout.requestedOpen = !popout.requestedOpen
            }
            Bard.BarPopoutFocus {
                id: guard
                trigger: popout.requestedOpen ? window.button : null
                panel: popout
                focused: true
                pointerInsidePanelOrBar: true
                onDismissRequested: popout.requestedOpen = false
            }
            BarWidgetPopout {
                id: popout
                anchors.fill: parent
                anchorX: trigger.x + trigger.width / 2
                barEdgeY: trigger.height
                preferredPanelWidth: 384
                preferredPanelHeight: 320
                focus: true
                reducedMotion: !window.motion
                contentComponent: Component {
                    ScratchPadPanel {
                        pad: window.pad
                        enabled: popout.requestedOpen && window.unlocked
                        visible: window.unlocked
                        onDismissRequested: popout.requestedOpen = false
                    }
                }
                onDismissRequested: requestedOpen = false
            }
        }
    }

    function open(pad, frame = false) {
        const win = createTemporaryObject(output, null, {pad});
        verify(!!win);
        win.requestActivate();
        tryCompare(win, "active", true);
        win.popout.connectedFrame = frame;
        mouseClick(win.button);
        tryCompare(win.popout, "requestedOpen", true);
        pad.editor = findChild(win.contentItem, "scratchPadEditor");
        tryCompare(pad.editor, "activeFocus", true);
        return win;
    }

    function button(win, suffix) {
        verify(waitForPolish(win));
        const control = findChild(win.contentItem, "scratchPad" + suffix);
        verify(!!control && control.visible && control.enabled, suffix);
        return control;
    }

    function test_placementAndPrivacy() {
        compare(ScratchPadWidgetSettings.defaults, {showIndicator: true});
        verify(ScratchPadWidgetSettings.valid({showIndicator: false}));
        for (const invalid of [{}, {showIndicator: 1}, {showIndicator: true, extra: true}])
            verify(!ScratchPadWidgetSettings.valid(invalid));
        // The shared model must outlive all output windows, including teardown.
        const pad = memoryPad.createObject(testCase, {text: "Private text"});
        const win = open(pad);
        const indicator = findChild(win.button, "scratchPadIndicator");
        for (const style of ["fluid", "precise", "structured", "simple"]) {
            win.style = style;
            for (const edge of ["top", "bottom", "left", "right"]) {
                win.button.edge = edge;
                compare(win.button.width, 40);
                compare(win.button.height, 40);
                verify(indicator.visible);
                verify(!win.button.Accessible.name.includes(pad.text));
            }
        }
        win.button.displaySettings = {showIndicator: false};
        verify(!indicator.visible);
        win.button.displaySettings = ScratchPadWidgetSettings.defaults;
        win.unlocked = false;
        verify(!indicator.visible);
        verify(!pad.editor.visible);
        compare(pad.text, "Private text");
    }

    function test_typingAndDismissal_data() {
        return [{tag: "detached", frame: false}, {tag: "connected", frame: true}];
    }

    function test_typingDuringOpening() {
        const pad = memoryPad.createObject(testCase);
        const win = createTemporaryObject(output, null, {pad, motion: true});
        win.requestActivate();
        tryCompare(win, "active", true);
        mouseClick(win.button);
        pad.editor = findChild(win.contentItem, "scratchPadEditor");
        tryVerify(() => win.popout.progress > 0);
        keyClick(Qt.Key_A);
        compare(pad.text, "a");
    }

    function test_typingAndDismissal(data) {
        const pad = memoryPad.createObject(testCase);
        const win = open(pad, data.frame);
        keyClick(Qt.Key_A);
        keyClick(Qt.Key_B);
        compare(pad.text, "ab");
        verify(pad.pending);
        verify(pad.editor.canUndo);
        win.guard.focused = false;
        tryCompare(win.popout, "requestedOpen", false);
        verify(!pad.pending);
        compare(pad.text, "ab");
        win.guard.focused = true;
        mouseClick(win.button);
        tryCompare(pad.editor, "activeFocus", true);
        compare(pad.editor.text, "ab");
        keyClick(Qt.Key_Escape);
        verify(!win.popout.requestedOpen);
        compare(pad.text, "ab");
    }

    function test_sharedTextAndSafeClear() {
        const pad = memoryPad.createObject(testCase);
        const first = open(pad);
        const editor = pad.editor;
        keyClick(Qt.Key_A);
        first.popout.requestedOpen = false;
        const second = open(pad, true);
        compare(pad.editor.text, "a");
        keyClick(Qt.Key_B);
        compare(editor.text, "ab");
        compare(pad.edits, 2);
        mouseClick(button(second, "Clear"));
        keyClick(Qt.Key_Escape);
        verify(second.popout.requestedOpen);
        compare(pad.text, "ab");
        mouseClick(button(second, "Clear"));
        pad.revision = "9";
        pad.text = "<b>new</b>";
        mouseClick(button(second, "Confirm"));
        compare(pad.text, "<b>new</b>");
        compare(editor.text, pad.text);
        compare(pad.editor.text, pad.text);
        compare(pad.edits, 2);
        mouseClick(button(second, "Clear"));
        mouseClick(button(second, "Confirm"));
        compare(editor.text, "");
        compare(pad.text, "");
        verify(!findChild(first.button, "scratchPadIndicator").visible);
        verify(!findChild(second.button, "scratchPadIndicator").visible);
    }

    function test_saveAndOpenHandoff() {
        const pad = memoryPad.createObject(testCase);
        const win = open(pad);
        keyClick(Qt.Key_S);
        pad.writable = false;
        mouseClick(button(win, "Save"));
        compare(pad.launches, []);
        verify(win.popout.requestedOpen);
        compare(pad.text, "s");
        pad.writable = true;
        mouseClick(button(win, "Retry"));
        verify(!pad.pending);
        mouseClick(button(win, "Open"));
        compare(pad.launches, [false]);
        pad.launchFinished(false);
        verify(win.popout.requestedOpen);
        mouseClick(button(win, "Save"));
        compare(pad.launches, [false, true]);
        pad.launchFinished(true);
        verify(!win.popout.requestedOpen);
        compare(pad.text, "s");
    }

    function test_reloadNeedsConfirmation() {
        const pad = memoryPad.createObject(testCase);
        const win = open(pad);
        keyClick(Qt.Key_X);
        pad.conflict = true;
        pad.error = "Review changes";
        mouseClick(button(win, "Retry"));
        mouseClick(button(win, "Cancel"));
        compare(pad.text, "x");
        mouseClick(button(win, "Retry"));
        mouseClick(button(win, "Confirm"));
        compare(pad.editor.text, "External copy");
        compare(pad.edits, 1);
    }
}
