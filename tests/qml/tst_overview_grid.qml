pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtTest
import "../../src/bard" as Bar

TestCase {
    id: test
    name: "OverviewGrid"
    when: windowShown

    Component {
        id: app
        ApplicationWindow {
            id: win
            visible: true
            width: 1424
            height: 772
            property alias overview: grid
            property var picked: null
            property int dismissals: 0
            Bar.OverviewGrid {
                id: grid
                anchors.fill: parent
                windows: Array.from({length: 9}, (_, index) => ({title: "App " + index, appId: String(index)}))
                preview: Component {
                    Rectangle {
                        objectName: "preview" + parent.windowData.appId
                        color: "transparent"
                    }
                }
                onChosen: row => win.picked = row
                onDismissed: ++win.dismissals
            }
        }
    }

    function open() {
        const win = createTemporaryObject(app, null);
        verify(win);
        win.requestActivate();
        tryCompare(win, "active", true);
        waitForRendering(win.overview);
        return win;
    }

    function test_choosesAndDismisses() {
        const win = open();
        const view = findChild(win.overview, "overviewWindows");
        compare(win.overview.columns, 3);
        compare(win.overview.rows, 3);
        verify(findChild(win.overview, "preview8"));
        mouseClick(findChild(win.overview, "preview6"));
        compare(win.picked, win.overview.windows[6]);
        keyClick(Qt.Key_Home);
        keyClick(Qt.Key_Right);
        keyClick(Qt.Key_Down);
        keyClick(Qt.Key_Return);
        compare(win.picked, win.overview.windows[4]);
        keyClick(Qt.Key_Tab);
        compare(view.currentIndex, 5);
        keyClick(Qt.Key_Escape);
        compare(win.dismissals, 1);
        mouseClick(win.overview, 8, 12);
        compare(win.dismissals, 2);
    }

    function test_emptyAndChangingWindows() {
        const win = open();
        win.width = 380;
        win.height = 460;
        tryCompare(win.overview, "columns", 1);
        keyClick(Qt.Key_End);
        keyClick(Qt.Key_Space);
        compare(win.picked, win.overview.windows[8]);
        win.overview.windows = [];
        win.picked = null;
        const view = findChild(win.overview, "overviewWindows");
        tryCompare(view, "count", 0);
        keyClick(Qt.Key_Return);
        compare(win.picked, null);
        keyClick(Qt.Key_Escape);
        compare(win.dismissals, 1);
        win.overview.windows = [{title: "New", appId: "abc"}];
        tryCompare(view, "count", 1);
        keyClick(Qt.Key_Return);
        compare(win.picked, win.overview.windows[0]);
    }
}
