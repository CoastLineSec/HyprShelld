import QtQuick
import QtTest
import HyprShelld.UI

TestCase {
    id: test

    name: "BarSurfaceStyles"
    visible: true
    when: windowShown
    width: 640
    height: 400

    property bool animate: false
    property bool contrast: false
    QtObject {
        id: appearance
        property string controlStyle: "simple"
        property string appearanceMode: "dark"
        property string appearanceAutomationSource: "desktop"
        property string scheduledAppearanceMode: ""
        property bool available: false
    }
    Binding { target: ShellTheme; property: "appearanceProvider"; value: appearance }
    Binding { target: ControlMetrics; property: "active"; value: true }
    Binding { target: ControlMetrics; property: "animationsEnabled"; value: test.animate }
    Binding { target: ControlMetrics; property: "contrastPreference"; value: test.contrast ? Qt.HighContrast : 0 }

    Component {
        id: popout
        BarWidgetPopout {
            width: 640
            height: 400
            anchorX: 320
            barEdgeY: 48
        }
    }

    function init() {
        test.animate = false;
        test.contrast = false;
        appearance.controlStyle = "simple";
    }

    function test_detached_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge}));
    }

    function test_detached(data) {
        const p = createTemporaryObject(popout, test, {barEdge: data.tag, requestedOpen: true});
        const bounds = p.panelRect;
        const button = findChild(p, "closeWidgetPreview");
        verify(button !== null);
        button.forceActiveFocus(Qt.TabFocusReason);
        for (const [style, radius] of [["simple", 14], ["fluid", 20], ["structured", 8], ["precise", 4]]) {
            appearance.controlStyle = style;
            compare(p.progress, 1);
            compare(p.panelRect, bounds);
            compare(p.panelRect.y, 56);
            compare(p.topRadius, radius);
            compare(p.bottomRadius, radius);
            compare(p.panelItem.bottomRightRadius, p.bottomRadius);
            compare(p.panelItem.topLeftRadius, p.topRadius);
            compare(p.panelItem.border.width, 1);
            compare(Boolean(p.panelItem.gradient), style === "fluid");
            compare(findChild(p, "closeWidgetPreview"), button);
            verify(button.activeFocus);
        }
        appearance.controlStyle = "fluid";
        test.contrast = true;
        verify(!p.panelItem.gradient);
        compare(p.panelItem.border.color, ShellTheme.onSurface);
    }

    function test_connected_data() {
        return ["left", "center", "right"].map(side => ({tag: side}));
    }

    function test_connected(data) {
        const p = createTemporaryObject(popout, test, {requestedOpen: true, connectedFrame: true,
            attachment: data.tag, bannerSide: data.tag === "left" ? "left" : "right", bannerProgress: 1});
        const bounds = p.panelRect;
        verify(bounds.height > 0);
        for (const style of ["fluid", "structured", "precise", "simple"]) {
            appearance.controlStyle = style;
            compare(p.panelRect, bounds);
            compare(p.cornerAttached, data.tag !== "center");
            compare(p.topRadius, 0);
            compare(p.bottomRadius, 14);
            verify(!p.panelItem.gradient);
            compare(p.panelItem.color.a, 0);
            compare(p.panelItem.border.width, 0);
        }
    }

    function test_motion() {
        test.animate = true;
        const p = createTemporaryObject(popout, test);
        const normal = p.travelDuration;
        appearance.controlStyle = "structured";
        const fast = p.travelDuration;
        appearance.controlStyle = "fluid";
        if (ControlMetrics.motionEnabled) {
            verify(fast > 0 && fast < normal && normal < p.travelDuration);
            p.requestedOpen = true;
            tryVerify(() => p.progress > 0 && p.progress < 0.68);
            compare(p.panelRect.y, p.barEdgeY);
            p.requestedOpen = false;
            test.animate = false;
            compare(p.progress, 0);
            test.animate = true;
        }
        p.requestedOpen = true;
        appearance.controlStyle = "precise";
        compare(p.travelDuration, 0);
        compare(p.progress, 1);
        p.requestedOpen = false;
        compare(p.progress, 0);
        p.reducedMotion = true;
        appearance.controlStyle = "fluid";
        p.requestedOpen = true;
        compare(p.progress, 1);
    }

    Component {
        id: workspace
        WorkspaceSwitcher {
            width: 80
            height: 40
            available: true
            outputName: "DP-1"
            workspaces: [{key: "workspace:1", workspaceId: 1, name: "1", numberLabel: "1",
                          active: true, occupied: true, urgent: false, applications: []}]
        }
    }

    function test_workspaceSelection() {
        const switcher = createTemporaryObject(workspace, test);
        const marker = findChild(switcher, "workspaceCircle-1");
        const label = findChild(switcher, "workspaceIdentifier-1");
        const ring = findChild(switcher, "workspaceFocusRing-1");
        compare(marker.radius, 7);
        compare(marker.height, 24);
        compare(marker.width, 32);
        verify(marker.gradient !== null);
        appearance.controlStyle = "fluid";
        compare(marker.color, ShellTheme.primary);
        compare(label.color, ShellTheme.primaryForeground);
        appearance.controlStyle = "structured";
        compare(marker.radius, 5);
        appearance.controlStyle = "precise";
        compare(marker.radius, 4);
        compare(marker.width, 24);
        test.contrast = true;
        compare(ring.border.width, 3);
        compare(ring.border.color, ShellTheme.onSurface);
    }
}
