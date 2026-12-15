pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: root
    name: "ActiveWindowWidget"
    when: windowShown
    width: 520
    height: 80
    visible: true

    Component {
        id: widget
        ActiveWindowWidget {
            displaySettings: ActiveWindowWidgetSettings.defaults
            appName: "Text Editor"
            windowTitle: "Chapter one — Draft"
        }
    }

    function settings(changes) {
        return Object.assign({}, ActiveWindowWidgetSettings.defaults, changes);
    }

    function test_stack_data() {
        const rows = [];
        for (const stackAlignment of ["left", "center", "right"]) {
            for (const emphasis of ["title", "app", "equal"])
                rows.push({tag: stackAlignment + "-" + emphasis, stackAlignment, emphasis});
        }
        return rows;
    }

    function test_stack(data) {
        const face = createTemporaryObject(widget, this, {
            displaySettings: settings({stackAlignment: data.stackAlignment, emphasis: data.emphasis})
        });
        const app = findChild(face, "activeWindowApp");
        const title = findChild(face, "activeWindowTitle");
        verify(face.visible && title.visible && app.visible);
        verify(title.y >= app.height);
        verify(title.y + title.height <= face.height);
        compare(app.horizontalAlignment, {left: Text.AlignLeft, center: Text.AlignHCenter, right: Text.AlignRight}[data.stackAlignment]);
        compare(title.horizontalAlignment, app.horizontalAlignment);
        compare(app.width, title.width);
        const delta = Math.sign(app.font.pixelSize - title.font.pixelSize);
        compare(delta, {app: 1, title: -1, equal: 0}[data.emphasis]);
    }

    function test_privacyAndChanges() {
        const face = createTemporaryObject(widget, this);
        const title = findChild(face, "activeWindowTitle");
        face.windowTitle = "<b>Document</b>\nPrivate";
        compare(title.text, "<b>Document</b> Private");
        compare(title.textFormat, Text.PlainText);
        verify(face.Accessible.name.includes("Private") && face.summary.includes("Private"));
        face.displaySettings = settings({showTitle: false});
        face.windowTitle = "Another document";
        compare(title.text, "");
        verify(!title.visible && !face.stacked);
        compare(face.Accessible.name, "Text Editor");
        compare(face.summary, "Text Editor");
        face.appName = "";
        compare(face.Accessible.name, "Application");
        face.active = false;
        verify(!face.visible && face.Accessible.ignored);
        compare(face.implicitWidth, 0);
        compare(face.implicitHeight, 0);
        compare(face.summary, "");
        compare(face.Accessible.name, "");
    }

    function test_horizontalAndWidth() {
        const face = createTemporaryObject(widget, this, {
            edge: "bottom", windowTitle: "A".repeat(1600),
            displaySettings: settings({maxWidth: 150, showIcon: false, layout: "horizontal"})
        });
        const app = findChild(face, "activeWindowApp");
        const title = findChild(face, "activeWindowTitle");
        verify(!findChild(face, "activeWindowIcon").visible);
        compare(face.implicitWidth, 150);
        compare(title.y, app.y);
        verify(title.x > app.width && title.visible);
        tryVerify(() => title.truncated);
        face.width = 48;
        verify(!title.visible && app.visible);
        face.width = 150;
        face.windowTitle = face.appName;
        verify(!title.visible);
        face.windowTitle = "";
        verify(!title.visible && face.implicitWidth < 150);
    }

    function test_vertical_data() {
        return ["left", "right"].map(edge => ({tag: edge, edge}));
    }

    function test_vertical(data) {
        const face = createTemporaryObject(widget, this, {edge: data.edge, displaySettings: settings({showIcon: false})});
        verify(findChild(face, "activeWindowIcon").visible);
        verify(!findChild(face, "activeWindowApp").visible);
        verify(!findChild(face, "activeWindowTitle").visible);
        compare(face.implicitWidth, 40);
        compare(face.implicitHeight, 40);
        verify(face.summary.includes("Chapter one"));
        face.displaySettings = settings({showTitle: false});
        compare(face.summary, "Text Editor");
    }
}
