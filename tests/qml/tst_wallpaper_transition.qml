pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: tests
    name: "WallpaperTransition"
    when: windowShown

    Component {
        id: harness
        Window {
            id: host
            width: 320
            height: 180
            visible: true
            property alias transition: transition
            function solid(color) {
                const context = canvas.getContext("2d");
                context.fillStyle = color;
                context.fillRect(0, 0, canvas.width, canvas.height);
                return canvas.toDataURL("image/png");
            }
            function stripes() {
                const context = canvas.getContext("2d");
                context.fillStyle = "blue";
                context.fillRect(0, 0, 32, 64);
                context.fillStyle = "lime";
                context.fillRect(32, 0, 32, 64);
                return canvas.toDataURL("image/png");
            }
            function landscape() {
                const context = wideCanvas.getContext("2d");
                context.fillStyle = "red";
                context.fillRect(0, 0, wideCanvas.width, wideCanvas.height);
                return wideCanvas.toDataURL("image/png");
            }
            Canvas {
                id: wideCanvas
                width: 64
                height: 36
                visible: false
            }
            Canvas {
                id: canvas
                width: 64
                height: 64
                visible: false
            }
            WallpaperTransition {
                id: transition
                width: 320
                height: 180
            }
        }
    }
    Component {
        id: signalSpy
        SignalSpy {}
    }
    function host(properties) {
        const result = createTemporaryObject(harness, tests);
        verify(result !== null);
        if (properties) {
            for (const name in properties)
                result.transition[name] = properties[name];
        }
        wait(20);
        return result;
    }
    function spy(target, name) {
        const result = createTemporaryObject(signalSpy, tests, { target: target, signalName: name });
        verify(result.valid);
        return result;
    }
    function seed(item) {
        verify(item.transition.present(item.solid("red")));
        tryCompare(item.transition, "currentReady", true);
    }
    function pixel(item, x, y, red, green, blue, tolerance = 3) {
        wait(20);
        const image = grabImage(item);
        verify(Math.abs(image.red(x, y) - red) <= tolerance, "red=" + image.red(x, y));
        verify(Math.abs(image.green(x, y) - green) <= tolerance, "green=" + image.green(x, y));
        verify(Math.abs(image.blue(x, y) - blue) <= tolerance, "blue=" + image.blue(x, y));
        compare(image.alpha(x, y), 255);
    }
    function paused(item, token = "test", fit = "cover") {
        verify(item.transition.prepare(token, item.solid("blue"), fit));
        tryCompare(item.transition, "nextReady", true);
        verify(item.transition.begin(token, 2000));
        tryCompare(item.transition, "running", true);
        findChild(item.transition, "wallpaperTransitionAnimation").pause();
        item.transition.progress = 0.5;
    }
    function effects() {
        return ["none", "crossfade", "slide", "wipe", "zoom", "circle"];
    }
    function test_preparePreservesOld_data() {
        return effects().map(effect => ({ tag: effect, effect: effect }));
    }
    function test_preparePreservesOld(data) {
        const item = host({ effect: data.effect });
        seed(item);
        const prepared = spy(item.transition, "prepared");
        verify(item.transition.prepare("ready", item.solid("blue")));
        tryCompare(prepared, "count", 1);
        compare(item.transition.running, false);
        compare(item.transition.phase, "ready");
        pixel(item.transition, 160, 90, 255, 0, 0);
    }
    function test_endpointsRetainDecodedTarget_data() {
        const cases = [];
        for (const effect of effects()) {
            for (const fit of ["cover", "contain", "tile"])
                cases.push({ tag: effect + "-" + fit, effect: effect, fit: fit });
        }
        return cases;
    }
    function test_endpointsRetainDecodedTarget(data) {
        const item = host({ effect: data.effect });
        seed(item);
        const completed = spy(item.transition, "finished");
        verify(item.transition.prepare("endpoint", item.solid("blue"), data.fit));
        tryCompare(item.transition, "nextReady", true);
        const next = item.transition.nextPlane;
        verify(item.transition.begin("endpoint", 100));
        tryCompare(completed, "count", 1);
        compare(item.transition.currentPlane, next);
        compare(item.transition.currentReady, true);
        compare(item.transition.currentFit, data.fit);
        compare(item.transition.nextPlane.imageSource.toString(), "");
        compare(item.transition.running, false);
        const changes = spy(item.transition, "progressChanged");
        wait(60);
        compare(changes.count, 0);
        compare(completed.count, 1);
        pixel(item.transition, 160, 90, 0, 0, 255);
        if (data.fit === "contain")
            pixel(item.transition, 10, 90, 0, 0, 0);
    }
    function test_crossfadeOpaqueBlend() {
        const item = host();
        seed(item);
        paused(item);
        pixel(item.transition, 160, 90, 128, 0, 128);
    }
    function test_containFadesBlackBackingTogether() {
        const item = host();
        seed(item);
        paused(item, "contain", "contain");
        pixel(item.transition, 10, 90, 128, 0, 0);
        pixel(item.transition, 160, 90, 128, 0, 128);
    }
    function test_slideDirections_data() {
        return ["left", "right", "up", "down"].map(direction => ({ tag: direction, direction: direction }));
    }
    function test_slideDirections(data) {
        const item = host({ effect: "slide", direction: data.direction });
        seed(item);
        paused(item);
        const next = item.transition.nextPlane;
        const current = item.transition.currentPlane;
        if (data.direction === "left" || data.direction === "right") {
            const sign = data.direction === "left" ? -1 : 1;
            compare(current.x, sign * 160);
            compare(next.x, -sign * 160);
            pixel(item.transition, 40, 90, sign < 0 ? 255 : 0, 0, sign < 0 ? 0 : 255);
            pixel(item.transition, 280, 90, sign < 0 ? 0 : 255, 0, sign < 0 ? 255 : 0);
        } else {
            const sign = data.direction === "up" ? -1 : 1;
            compare(current.y, sign * 90);
            compare(next.y, -sign * 90);
            pixel(item.transition, 160, 20, sign < 0 ? 255 : 0, 0, sign < 0 ? 0 : 255);
            pixel(item.transition, 160, 160, sign < 0 ? 0 : 255, 0, sign < 0 ? 255 : 0);
        }
    }
    function test_zoomIsSubtleOpaqueFade() {
        const item = host({ effect: "zoom" });
        seed(item);
        paused(item);
        fuzzyCompare(item.transition.nextPlane.scale, 1.03, 0.00001);
        pixel(item.transition, 160, 90, 128, 0, 128);
    }
    function test_maskVisuals_data() {
        return ["left", "right", "up", "down"].map(direction => ({ tag: "wipe-" + direction, effect: "wipe", direction: direction }))
            .concat([{ tag: "circle", effect: "circle", direction: "left" }]);
    }
    function test_maskVisuals(data) {
        const item = host({ effect: data.effect, direction: data.direction });
        seed(item);
        console.info("WALLPAPER_MASK_BACKEND", item.transition.maskEffectsSupported ? "shader" : "software-fallback");
        if (!item.transition.maskEffectsSupported) {
            compare(item.transition.effectSupported, false);
            verify(item.transition.prepare("fallback", item.solid("blue")));
            verify(item.transition.begin("fallback", 2000));
            tryCompare(item.transition, "phase", "complete");
            compare(item.transition.running, false);
            pixel(item.transition, 160, 90, 0, 0, 255);
            return;
        }
        paused(item);
        if (data.effect === "circle") {
            pixel(item.transition, 160, 90, 0, 0, 255);
            pixel(item.transition, 10, 10, 255, 0, 0);
        } else if (data.direction === "left" || data.direction === "right") {
            const left = data.direction === "left";
            pixel(item.transition, 40, 90, left ? 255 : 0, 0, left ? 0 : 255);
            pixel(item.transition, 280, 90, left ? 0 : 255, 0, left ? 255 : 0);
            wait(20);
            const midpoint = grabImage(item.transition);
            verify(midpoint.blue(160, 90) > 80 && midpoint.blue(160, 90) < 175, "soft wipe edge");
        } else {
            const up = data.direction === "up";
            pixel(item.transition, 160, 20, up ? 255 : 0, 0, up ? 0 : 255);
            pixel(item.transition, 160, 160, up ? 0 : 255, 0, up ? 255 : 0);
        }
    }
    function test_tileDoesNotRescaleSource() {
        const item = host();
        verify(item.transition.present(item.stripes(), "tile"));
        tryCompare(item.transition, "currentReady", true);
        pixel(item.transition, 8, 8, 0, 0, 255);
        pixel(item.transition, 40, 8, 0, 255, 0);
        pixel(item.transition, 72, 8, 0, 0, 255);
    }
    function test_containRoundsBothPhysicalEdges() {
        const item = host();
        item.transition.width = 3416;
        item.transition.height = 1344;
        verify(item.transition.present(item.landscape(), "contain"));
        tryCompare(item.transition, "currentReady", true);
        compare(item.transition.currentPlane.paintedWidth, 2390);
        compare(item.transition.currentPlane.paintedHeight, 1344);
    }
    function test_reducedMotion_data() {
        return effects().map(effect => ({ tag: effect, effect: effect }));
    }
    function test_reducedMotion(data) {
        const item = host({ effect: data.effect, motionEnabled: false });
        seed(item);
        verify(item.transition.prepare("reduce", item.solid("blue")));
        verify(item.transition.begin("reduce", 2000, true));
        tryCompare(item.transition, "phase", "complete");
        compare(item.transition.motionEnabled, false);
        compare(item.transition.running, false);
        pixel(item.transition, 160, 90, 0, 0, 255);
    }
    function test_reduceDuringAnimationCompletesOnce() {
        const item = host();
        seed(item);
        const completed = spy(item.transition, "finished");
        paused(item);
        item.transition.motionEnabled = false;
        compare(item.transition.phase, "complete");
        compare(completed.count, 1);
        wait(50);
        compare(completed.count, 1);
    }
    function test_noPreviousImageCompletesImmediately() {
        const item = host({ effect: "slide" });
        verify(item.transition.prepare("initial", item.solid("blue")));
        verify(item.transition.begin("initial", 2000));
        tryCompare(item.transition, "phase", "complete");
        compare(item.transition.running, false);
        pixel(item.transition, 160, 90, 0, 0, 255);
    }
    function test_animateArgumentDoesNotChangeMotionPreference() {
        const item = host();
        seed(item);
        verify(item.transition.prepare("static", item.solid("blue")));
        verify(item.transition.begin("static", 2000, false));
        tryCompare(item.transition, "phase", "complete");
        compare(item.transition.motionEnabled, true);
        compare(item.transition.running, false);
    }
    function test_activePresetIsFrozenUntilNextRequest() {
        const item = host({ effect: "slide", direction: "right" });
        seed(item);
        paused(item);
        item.transition.effect = "circle";
        item.transition.direction = "up";
        compare(item.transition.activeEffect, "slide");
        compare(item.transition.activeDirection, "right");
        pixel(item.transition, 40, 90, 0, 0, 255);
        pixel(item.transition, 280, 90, 255, 0, 0);
        verify(item.transition.finish("test"));
        verify(item.transition.prepare("new", item.solid("red")));
        compare(item.transition.activeEffect, "circle");
        compare(item.transition.activeDirection, "up");
    }
    function test_explicitDecodeSizeDoesNotTrackWindowMapping() {
        const item = host();
        item.transition.decodeWidth = 640;
        item.transition.decodeHeight = 360;
        seed(item);
        const changes = spy(item.transition, "currentReadyChanged");
        item.transition.width += 80;
        item.transition.height += 50;
        wait(50);
        compare(item.transition.currentReady, true);
        compare(changes.count, 0);
    }
    function test_cancelAndReplaceRejectStaleTokens() {
        const item = host();
        seed(item);
        const completed = spy(item.transition, "finished");
        const cancelled = spy(item.transition, "cancelled");
        paused(item, "older");
        verify(item.transition.prepare("latest", item.solid("lime")));
        compare(cancelled.count, 1);
        compare(item.transition.begin("older", 0), false);
        compare(item.transition.finish("older"), false);
        compare(item.transition.cancel("older"), false);
        pixel(item.transition, 160, 90, 255, 0, 0);
        verify(item.transition.begin("latest", 0));
        tryCompare(completed, "count", 1);
        compare(completed.signalArguments[0][0], "latest");
        pixel(item.transition, 160, 90, 0, 255, 0);
    }
    function test_missingImageRetainsOld() {
        const item = host();
        seed(item);
        const failed = spy(item.transition, "failed");
        ignoreWarning(/.*QML (Image|QQuickImage\*?): Cannot open:.*missing-wallpaper.png.*/);
        verify(item.transition.prepare("missing", Qt.resolvedUrl("missing-wallpaper.png")));
        item.transition.begin("missing");
        tryCompare(failed, "count", 1);
        compare(item.transition.phase, "error");
        compare(item.transition.pending, false);
        pixel(item.transition, 160, 90, 255, 0, 0);
    }
    function test_invalidRequestsAreInert() {
        const item = host();
        seed(item);
        compare(item.transition.prepare("", item.solid("blue")), false);
        compare(item.transition.prepare("bad", item.solid("blue"), "stretch"), false);
        item.transition.effect = "invented";
        compare(item.transition.prepare("bad", item.solid("blue")), false);
        item.transition.effect = "crossfade";
        item.transition.direction = "diagonal";
        compare(item.transition.prepare("bad", item.solid("blue")), false);
        item.transition.direction = "left";
        verify(item.transition.prepare("valid", item.solid("blue")));
        compare(item.transition.prepare("valid", item.solid("lime")), false);
        compare(item.transition.begin("valid", -1), false);
        compare(item.transition.begin("valid", 2001), false);
        compare(item.transition.begin("valid", NaN), false);
        compare(item.transition.finish("stale"), false);
        verify(item.transition.cancel("valid"));
        pixel(item.transition, 160, 90, 255, 0, 0);
    }
}
