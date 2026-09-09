import QtQuick
import QtTest
import "../../src/surfaced/WallpaperTransitionRouting.js" as Routing

TestCase {
    name: "WallpaperTransitionRouting"

    function test_initialRequestPreparesOnlyOnce() {
        const screen = { name: "DP-1" };
        const initial = Routing.next("", null, "first", [screen], true);
        compare(initial.action, "replace");
        compare(initial.token, "first");
        const prepare = Routing.next(initial.token, null, "first", [screen], true);
        compare(prepare.action, "prepare");
        verify(prepare.screen === screen);
        compare(Routing.next(initial.token, prepare.screen, "first", [screen], true).action, "keep");
    }
    function test_sameOutputReplacementUnloadsBeforePreparingTheNewPair() {
        const screen = { name: "DP-1" };
        const replacement = Routing.next("old", screen, "new", [screen], true);
        compare(replacement.action, "replace");
        compare(replacement.token, "new");
        verify(replacement.screen === undefined);
        // The router applies the empty-screen turn before calling this again.
        const next = Routing.next(replacement.token, null, "new", [screen], true);
        compare(next.action, "prepare");
        verify(next.screen === screen);
    }
    function test_replacementDuringTheEmptyTurnKeepsOnlyLatest() {
        const screen = { name: "DP-1" };
        const next = Routing.next("middle", null, "latest", [screen], true);
        compare(next.action, "replace");
        compare(next.token, "latest");
        const prepared = Routing.next(next.token, null, "latest", [screen], true);
        compare(prepared.action, "prepare");
    }
    function test_emptyRequestClearsBothMappedAndPendingRoutes() {
        const screen = { name: "DP-1" };
        compare(Routing.next("old", screen, "", [screen], true).action, "clear");
        compare(Routing.next("old", null, undefined, [screen], true).action, "clear");
    }
    function test_missingDuplicateOrReplacedOutputFailsWithoutRetargeting() {
        const screen = { name: "DP-1" };
        const replacement = { name: "DP-1" };
        for (const matches of [[], [screen, replacement], [replacement]]) {
            const route = Routing.next("current", screen, "current", matches, true);
            compare(route.action, "fail");
            compare(route.reason, "output");
        }
        compare(Routing.next("current", null, "current", [], true).action, "fail");
        compare(Routing.next("current", null, "current", [screen, replacement], true).action, "fail");
    }
    function test_disabledMotionAvoidsPreparationButRetainsExistingEndpoint() {
        const screen = { name: "DP-1" };
        const newRoute = Routing.next("current", null, "current", [screen], false);
        compare(newRoute.action, "fail");
        compare(newRoute.reason, "motion");
        // An existing effect handles reduced motion by reaching its endpoint;
        // routing must not map another surface or abandon a valid underlay hold.
        compare(Routing.next("current", screen, "current", [screen], false).action, "keep");
    }
}
