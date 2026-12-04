pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import "../../src/launcherd" as Surface

TestCase {
    id: testCase

    name: "LauncherSurfaceRouter"

    Component {
        id: routerComponent

        Surface.LauncherSurfaceRouter {}
    }

    function createRouter(properties) {
        const router = createTemporaryObject(
            routerComponent,
            testCase,
            properties || {}
        );
        verify(router !== null);
        return router;
    }

    function test_refusesToOpenWithoutAnOutput() {
        const router = createRouter();
        compare(router.requestOpen("DP-1"), false);
        compare(router.presented, false);
        compare(router.targetOutputName, "");
    }

    function test_resolvesRequestedFocusedAndFirstOutput() {
        const router = createRouter({
            availableOutputNames: ["DP-1", "HDMI-A-1"],
            focusedOutputName: "HDMI-A-1"
        });
        compare(router.resolvedOutputName("DP-1"), "DP-1");
        compare(router.resolvedOutputName("missing"), "HDMI-A-1");
        router.focusedOutputName = "missing";
        compare(router.resolvedOutputName(""), "DP-1");
    }

    function test_openRetargetAndTogglePreserveOneSurface() {
        const router = createRouter({
            availableOutputNames: ["DP-1", "HDMI-A-1"],
            focusedOutputName: "DP-1"
        });
        const openedSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "opened"
        });
        const retargetedSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "retargeted"
        });
        const closedSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "closed"
        });

        compare(router.requestOpen("DP-1"), true);
        compare(router.presented, true);
        compare(router.targetOutputName, "DP-1");
        compare(openedSpy.count, 1);
        compare(router.requestOpen("DP-1"), true);
        compare(openedSpy.count, 1);

        compare(router.toggle("HDMI-A-1"), true);
        compare(router.targetOutputName, "HDMI-A-1");
        compare(retargetedSpy.count, 1);
        compare(closedSpy.count, 0);

        compare(router.toggle("HDMI-A-1"), true);
        compare(router.presented, false);
        compare(router.targetOutputName, "");
        compare(closedSpy.count, 1);
        compare(closedSpy.signalArguments[0][0], "toggle");
    }

    function test_barToggleUsesOnlyTheClickedOutput() {
        const router = createRouter({
            availableOutputNames: ["DP-1", "HDMI-A-1", "malformed\noutput"],
            focusedOutputName: "DP-1"
        });
        compare(router.toggleOutput(""), false);
        compare(router.toggleOutput("missing"), false);
        compare(router.toggleOutput("malformed\noutput"), false);
        compare(router.presented, false);

        verify(router.toggleOutput("HDMI-A-1"));
        compare(router.targetOutputName, "HDMI-A-1");
        compare(router.toggleOutput("missing"), false);
        compare(router.targetOutputName, "HDMI-A-1");

        router.availableOutputNames = ["DP-1"];
        compare(router.toggleOutput("HDMI-A-1"), false);
        compare(router.presented, false);
        verify(router.toggle("HDMI-A-1"));
        compare(router.targetOutputName, "DP-1");
    }

    function test_defaultAndExplicitModesRemainClosedAndDeliberate() {
        const router = createRouter({
            availableOutputNames: ["DP-1"],
            focusedOutputName: "DP-1",
            defaultSurfaceMode: "search-bar"
        });
        const modeSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "modeChanged"
        });
        const retargetedSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "retargeted"
        });

        verify(router.requestOpen("DP-1"));
        compare(router.surfaceMode, "search-bar");
        compare(modeSpy.count, 1);

        // Switching mode on the same output keeps the one owned surface and
        // does not misreport an output retarget.
        verify(router.requestOpenMode("DP-1", "full-launcher"));
        compare(router.presented, true);
        compare(router.surfaceMode, "full-launcher");
        compare(modeSpy.count, 2);
        compare(retargetedSpy.count, 0);

        // The active explicit mode toggles closed, while a different explicit
        // mode switches in place.
        verify(router.toggleMode("DP-1", "search-bar"));
        compare(router.presented, true);
        compare(router.surfaceMode, "search-bar");
        verify(router.toggleMode("DP-1", "search-bar"));
        compare(router.presented, false);
        compare(router.surfaceMode, "search-bar");
    }

    function test_invalidModeNeverOpensOrReplacesTheSurface() {
        const router = createRouter({
            availableOutputNames: ["DP-1"],
            defaultSurfaceMode: "not-a-mode"
        });

        // Invalid persisted input fails to the closed built-in default.
        verify(router.requestOpen("DP-1"));
        compare(router.surfaceMode, "full-launcher");
        compare(router.requestOpenMode("DP-1", "all"), false);
        compare(router.surfaceMode, "full-launcher");
        compare(router.presented, true);
    }

    function test_outputRemovalClosesInsteadOfMovingTheSurface() {
        const router = createRouter({
            availableOutputNames: ["DP-1", "DP-2"],
            focusedOutputName: "DP-1"
        });
        const closedSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "closed"
        });
        verify(router.requestOpen("DP-2"));

        router.availableOutputNames = ["DP-1"];
        compare(router.presented, false);
        compare(router.targetOutputName, "");
        compare(closedSpy.count, 1);
        compare(closedSpy.signalArguments[0][0], "output-removed");
    }

    function test_dismissIsIdempotentAndNormalizesItsReason() {
        const router = createRouter({
            availableOutputNames: ["DP-1"]
        });
        const closedSpy = createTemporaryObject(signalSpy, testCase, {
            target: router,
            signalName: "closed"
        });
        verify(router.requestOpen("DP-1"));
        compare(router.dismiss(""), true);
        compare(closedSpy.signalArguments[0][0], "dismissed");
        compare(router.dismiss("again"), false);
        compare(closedSpy.count, 1);
    }

    Component {
        id: signalSpy

        SignalSpy {}
    }
}
