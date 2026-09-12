import QtQuick
import QtQuick.Controls
import QtQuick.Window
import QtTest
import "../../src/settings" as Settings

TestCase {
    id: testCase
    name: "GestureEditorGeometry"
    when: windowShown

    Component {
        id: hostComponent
        Window {
            id: host
            width: 423
            height: 480
            visible: true
            property alias editor: editor

            ScrollView {
                anchors.fill: parent
                contentWidth: availableWidth
                Settings.GestureEditor {
                    id: editor
                    width: parent.width
                    controlsEnabled: true
                    gesture: ({
                        id: "special-workspace", fingers: 4,
                        direction: "left", modifiers: ["super"],
                        scale: 1.2, disableInhibit: false,
                        action: {
                            type: "special",
                            workspace: "long-special-workspace-name"
                        }
                    })
                    onRecordModified: record => gesture = record
                }
            }
        }
    }

    function test_specialWorkspaceFieldUsesItsOwnTextMetrics() {
        const host = createTemporaryObject(hostComponent, testCase);
        verify(host !== null);
        const editor = host.editor;
        const field = findChild(editor, "gestureSpecialWorkspace");
        verify(field !== null);
        verify(waitForRendering(editor));
        const expectedHeight = () => Math.max(
            editor.minimumTargetSize, field.implicitBackgroundHeight,
            field.contentHeight + field.topPadding + field.bottomPadding
        );
        tryCompare(field, "implicitHeight", expectedHeight());
        verify(editor.implicitHeight > field.implicitHeight * 3);

        field.font.pixelSize = 36;
        tryCompare(field, "implicitHeight", expectedHeight());
        verify(field.implicitHeight >= field.contentHeight
            + field.topPadding + field.bottomPadding);
        host.width = 620;
        verify(waitForPolish(host, 1000));
        compare(field.implicitHeight, expectedHeight());

        editor.setAction("cursorZoom");
        verify(waitForPolish(host, 1000));
        editor.setAction("special");
        verify(waitForPolish(host, 1000));
        compare(field.implicitHeight, expectedHeight());
        compare(editor.gesture.action.workspace, "special");
    }
}
