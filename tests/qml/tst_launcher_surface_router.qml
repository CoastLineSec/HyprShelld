pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import "../../src/surfaced" as Surface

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
