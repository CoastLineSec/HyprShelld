pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window
import QtTest
import HyprShelld.UI

TestCase {
    id: testCase
    name: "MediaWidget"
    when: windowShown
    width: 400
    height: 360
    visible: true

    Component {
        id: source
        QtObject {
            property string dbusName: "org.mpris.MediaPlayer2.studio"
            property string identity: "Studio"
            property string trackTitle: "The long way home"
            property string trackArtist: "Coast"
            property string trackAlbum: "Tides"
            property string trackArtUrl: ""
            property int playbackState: 1
            readonly property bool isPlaying: playbackState === 1
            property bool canControl: true
            property bool canPlay: true
            property bool canPause: true
            property bool canGoNext: true
            property bool canGoPrevious: true
            property bool canSeek: true
            property bool lengthSupported: true
            property bool positionSupported: true
            property real length: 240
            property real position: 15
            property int uniqueId: 1
            property int requests: 0
            function next() { ++requests; ++uniqueId; }
            function previous() { ++requests; --uniqueId; }
            function pause() { ++requests; playbackState = 2; }
            function play() { ++requests; playbackState = 1; }
            function stop() { ++requests; playbackState = 0; }
        }
    }
    Component {
        id: session
        MediaSession { pausedState: 2; sources: [] }
    }
    Component {
        id: panel
        MediaPanel { width: 348; height: 282 }
    }
    Component {
        id: button
        MediaButton { displaySettings: MediaWidgetSettings.defaults }
    }

    function test_selection() {
        const a = createTemporaryObject(source, this);
        const b = createTemporaryObject(source, this, {dbusName: "org.mpris.MediaPlayer2.other", playbackState: 2});
        const m = createTemporaryObject(session, this, {sources: [a, b]});
        compare(m.player, a);
        m.select(b);
        compare(m.player, b);
        m.sources = [a];
        compare(m.player, a);
        compare(m.chosen, null);
    }
    function test_followsPlaybackAndIgnoresMirrors() {
        const a = createTemporaryObject(source, this, {playbackState: 0});
        const b = createTemporaryObject(source, this, {dbusName: "org.mpris.MediaPlayer2.other", playbackState: 2});
        const proxy = createTemporaryObject(source, this, {dbusName: "org.mpris.MediaPlayer2.playerctld"});
        const m = createTemporaryObject(session, this, {sources: [a, b, proxy]});
        compare(m.player, b);
        compare(m.players.length, 2);
        verify(m.activeTrack);
        a.play();
        compare(m.player, a);
        b.play();
        b.canControl = false;
        compare(m.player, a);
        m.select(b);
        compare(m.player, b);
        m.select(null);
        compare(m.player, a);
        m.sources = [proxy];
        compare(m.player, proxy);
        m.sources = [];
        verify(!m.activeTrack && !m.player);
    }

    function test_keysShareSelectionWithoutAWidget() {
        const a = createTemporaryObject(source, this);
        const b = createTemporaryObject(source, this, {dbusName: "org.mpris.MediaPlayer2.other", playbackState: 2});
        const m = createTemporaryObject(session, this, {sources: [a, b]});
        m.togglePlaying();
        compare(a.playbackState, 2);
        // The other paused app sorts first. Resuming must still address a.
        compare(m.player, a);
        m.togglePlaying();
        compare(a.playbackState, 1);
        m.select(b);
        m.pause();
        compare(b.requests, 0);
        m.play();
        m.play();
        compare(b.requests, 1);
        m.next();
        compare(b.uniqueId, 2);
        m.previous();
        compare(b.uniqueId, 1);
        m.stop();
        m.stop();
        compare(b.playbackState, 0);
        compare(b.requests, 4);
        compare(m.player, b);
        m.togglePlaying();
        compare(b.playbackState, 1);
        compare(a.requests, 2);
        m.sources = [a];
        compare(m.resumeTarget, null);
        m.pause();
        compare(a.playbackState, 2);
    }

    function test_keysNeverFallThroughToAnotherPlayer() {
        const a = createTemporaryObject(source, this);
        const b = createTemporaryObject(source, this, {dbusName: "org.mpris.MediaPlayer2.other", canControl: false});
        const m = createTemporaryObject(session, this, {sources: [a, b]});
        m.select(b);
        m.togglePlaying();
        m.pause();
        m.stop();
        m.previous();
        m.next();
        b.canControl = true;
        b.canPause = b.canPlay = b.canGoPrevious = b.canGoNext = false;
        m.togglePlaying();
        m.pause();
        m.previous();
        m.next();
        b.playbackState = 2;
        m.togglePlaying();
        m.play();
        compare(b.requests, 0);
        compare(a.requests, 0);
    }

    function test_keysIgnoreLockAndMissingPlayer() {
        const a = createTemporaryObject(source, this);
        const m = createTemporaryObject(session, this, {sources: [a]});
        m.select(a);
        m.pause();
        m.active = false;
        compare(m.chosen, null);
        compare(m.resumeTarget, null);
        for (const active of [false, true]) {
            if (active) m.sources = [];
            m.active = active;
            compare(m.player, null);
            m.play();
            m.togglePlaying();
            m.pause();
            m.stop();
            m.next();
            m.previous();
        }
        compare(a.requests, 1);
        m.sources = [a];
        m.play();
        compare(a.requests, 2);
    }

    function test_bar_data() {
        return ["left", "right", "top", "bottom"].map(edge => ({tag: edge, edge}));
    }

    function test_bar(data) {
        const player = createTemporaryObject(source, this, {playbackState: 0});
        const media = createTemporaryObject(session, this, {sources: [player]});
        const face = createTemporaryObject(button, this, {media, edge: data.edge});
        const label = findChild(face, "mediaCaption");
        compare(face.implicitWidth, 0);
        compare(face.implicitHeight, 0);
        player.play();
        verify(face.shown && face.implicitWidth > 0);
        compare(face.showText, data.edge === "top" || data.edge === "bottom");
        verify(face.summary.includes("Coast"));
        tryCompare(label, "visible", face.showText);
        player.pause();
        verify(face.shown && face.summary.includes("Paused"));
        player.trackTitle = "<b>" + "Long".repeat(220) + "</b>";
        face.displaySettings = {display: "title", maxWidth: 105, showArtwork: false};
        verify(!face.showArt);
        tryCompare(face, "implicitWidth", face.vertical ? 40 : 105);
        compare(label.textFormat, Text.PlainText);
        if (!face.vertical) {
            compare(label.text, player.trackTitle);
            tryVerify(() => label.truncated);
        }
        face.displaySettings = {display: "icon", hideWhenInactive: false};
        compare(face.implicitWidth, 40);
        verify(!label.visible);
        media.sources = [];
        verify(face.shown && !face.showArt && !face.summary.includes("Coast"));
        face.displaySettings = MediaWidgetSettings.defaults;
        compare(face.implicitWidth, 0);
    }

    function fixture() {
        const a = createTemporaryObject(source, this);
        const b = createTemporaryObject(source, this, {dbusName: "org.mpris.MediaPlayer2.other", playbackState: 2});
        const media = createTemporaryObject(session, this, {sources: [a, b]});
        const view = createTemporaryObject(panel, this.Window.window.contentItem, {media});
        verify(view);
        wait(10);
        return {a, b, view, media, selector: findChild(view, "mediaPlayerSelector"),
            seek: findChild(view, "mediaSeek"), toggle: findChild(view, "mediaPlayPause"),
            next: findChild(view, "mediaNext"), previous: findChild(view, "mediaPrevious")};
    }

    function test_controlsFollowChosenPlayer() {
        const f = fixture();
        compare(f.selector.currentIndex, 0);
        compare(f.view.choices.length, 3);
        verify(f.view.choices[1].label !== f.view.choices[2].label);
        mouseClick(f.toggle);
        compare(f.a.playbackState, 2);
        f.selector.activated(1);
        compare(f.media.player, f.b);
        mouseClick(f.toggle);
        compare(f.b.playbackState, 1);
        mouseClick(f.next);
        compare(f.b.uniqueId, 2);
        mouseClick(f.previous);
        compare(f.b.uniqueId, 1);
        f.b.canGoNext = false;
        f.b.canSeek = false;
        f.b.canPause = false;
        verify(!f.next.enabled && !f.seek.enabled && !f.toggle.enabled && f.previous.enabled);
        f.b.canControl = false;
        verify(!f.previous.enabled);
        f.b.positionSupported = false;
        verify(!f.seek.visible);
        f.media.sources = [f.a];
        compare(f.selector.currentIndex, 0);
        compare(f.view.player, f.a);
        verify(f.seek.visible);
        f.a.length = 0;
        verify(!f.seek.visible);
        f.media.sources = [];
        verify(!f.selector.visible && !f.next.visible && !f.toggle.visible && !f.seek.visible);
        compare(f.view.clock(3661.99), "1:01:01");
    }

    function test_seekPointerAndKeyboard() {
        const f = fixture();
        const slider = f.seek;
        compare(slider.value, 15);
        let writes = 0;
        f.a.positionChanged.connect(() => ++writes);
        mouseClick(slider, slider.width * 0.7, slider.height / 2);
        compare(writes, 1);
        verify(f.a.position > 150 && f.a.position < 190);
        mouseDrag(slider, slider.width * 0.7, slider.height / 2, -slider.width * 0.4, 0);
        compare(writes, 2);
        verify(f.a.position > 40 && f.a.position < 95);
        const before = f.a.position;
        slider.forceActiveFocus();
        keyClick(Qt.Key_Right);
        compare(writes, 3);
        verify(f.a.position > before);
    }

    function test_seekAbortsOnChange_data() {
        return ["track", "player", "disappear", "disable", "dismiss"].map(tag => ({tag}));
    }

    function test_seekAbortsOnChange(data) {
        const f = fixture();
        const slider = f.seek;
        mousePress(slider, 16, slider.height / 2);
        mouseMove(slider, slider.width / 2, slider.height / 2, 20, Qt.LeftButton);
        verify(slider.pressed);
        if (data.tag === "track") f.a.next();
        if (data.tag === "player") f.media.select(f.b);
        if (data.tag === "disappear") f.media.sources = [];
        if (data.tag === "disable") f.a.canSeek = false;
        if (data.tag === "dismiss") f.view.enabled = false;
        mouseRelease(slider, slider.width / 2, slider.height / 2);
        compare(f.a.position, 15);
        compare(f.b.position, 15);
    }

    function test_artworkFallback() {
        const f = fixture();
        const cover = findChild(f.view, "mediaCover");
        const png = "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=";
        for (const invalid of ["https://example.invalid/cover.png", "file://remote.invalid/path",
                "image://icon/cover", "data:image/svg+xml;base64,PHN2Zy8+", "file:///dev/null"]) {
            f.a.trackArtUrl = png;
            tryCompare(cover, "ready", true);
            f.a.trackArtUrl = invalid;
            verify(!cover.ready);
            wait(10);
            verify(!cover.ready);
        }
        f.a.trackArtUrl = png;
        f.view.showArtwork = false;
        compare(cover.source, "");
        wait(20);
        verify(!cover.ready);
        f.view.showArtwork = true;
        tryCompare(cover, "ready", true);
        f.media.select(f.b);
        verify(!cover.ready);
    }
}
