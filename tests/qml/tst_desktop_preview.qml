pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    name: "DesktopPreview"
    when: windowShown
    visible: true
    width: 450
    height: 300

    Component {
        id: stateComponent
        Settings.DesktopPreviewState {
            connector: "DP-1"
            displayWidth: 1600
            displayHeight: 900
            wallpaper: null
            bar: ({
                connectedFrameEnabled: true, connectedFrameOutput: "DP-2",
                standaloneBarOutput: "DP-1", standaloneDockOutput: "DP-1",
                standaloneBarEdge: "left", standaloneDockEdge: "bottom",
                connectedFrameBarEdge: "bottom", connectedFrameDockEdge: "right",
                barHeight: 42, barAttachmentMode: "automatic",
                borderDraftEnabled: true, borderDraftWidth: 2, borderDraftRadius: 13,
                spacingDraftInner: 8, spacingDraftOuter: 11,
                coreServiceAvailable: false, dockEnabled: true, dockPins: [],
                dockVisibilityMode: "always", dockIconSize: 48, dockItemSpacing: 8
            })
        }
    }

    Component {
        id: miniature
        Settings.DesktopMiniature { width: 400; height: 240; mode: "automatic" }
    }

    function test_outputAndEdges() {
        const state = createTemporaryObject(stateComponent, this);
        verify(state.showBar && state.showDock && !state.joined);
        compare(state.barEdge, "left");
        compare(state.dockEdge, "bottom");
        state.connector = "DP-2";
        verify(state.joined && state.showBar && state.showDock);
        compare(state.barEdge, "bottom");
        compare(state.dockEdge, "right");
        state.connector = "HDMI-A-1";
        verify(!state.joined && !state.showBar && !state.showDock);
    }

    function test_geometryDraftsAndDiscard() {
        const state = createTemporaryObject(stateComponent, this);
        // QtTest crops the grab to the logical size but samples physical pixels.
        // Keep the complete miniature inside that crop, even at fractional scale.
        const scale = Screen.devicePixelRatio;
        const w = 400, h = 225;
        const scene = createTemporaryObject(miniature, this, {
            desktop: state, width: w / scale, height: h / scale, cornerSurface: "#ff00ff"
        });
        verify(scene.split);
        // The same radius covers all four corners after compositing both
        // palettes. Neither half should have a rounded edge at the seam.
        waitForRendering(scene);
        const image = grabImage(this);
        const corner = (x, y) => image.red(x, y) === 255 && image.green(x, y) === 0 && image.blue(x, y) === 255;
        for (const y of [1, h - 2]) {
            verify(corner(1, y) && corner(w - 2, y));
            verify(!corner(w / 2, y));
        }
        scene.width = 400;
        scene.height = 240;
        compare(scene.factor, 0.25);
        state.displayWidth = 900;
        state.displayHeight = 1600;
        compare(scene.factor, 0.15);
        state.layout = {editingRail: 14, editingRadius: 24, editingDockSpacing: 17, editingDockSize: 40};
        state.preferences = {editingGap: 5};
        compare(state.railThickness, 14);
        compare(state.innerRadius, 24);
        compare(state.dockSize, 40);
        compare(state.dockSpacing, 17);
        compare(state.gapsIn, [5, 5, 5, 5]);
        state.appearance = {
            projectionInitialized: true, gapsOutId: "out", roundingId: "round", borderSizeId: "border",
            draftDirty: true, draftValue: key => ({out: [1, 2, 3, 4], round: 18, border: 4})[key]
        };
        compare(state.gapsOut, [1, 2, 3, 4]);
        compare(state.radius, 18);
        compare(state.borderWidth, 4);
        state.windows = {projectionInitialized: true, layoutId: "layout", draftValue: id => "master"};
        compare(state.windowLayout, "master");
        state.windows = null;
        compare(state.windowLayout, "dwindle");
        verify(state.pending);
        state.appearance = null;
        state.layout = null;
        state.preferences = null;
        compare(state.dockSize, 48);
        compare(state.dockSpacing, 8);
        compare(state.gapsIn, [8, 8, 8, 8]);
        compare(state.gapsOut, [11, 11, 11, 11]);
        compare(state.borderWidth, 2);
        verify(!state.pending);
        scene.visible = false;
    }

    Component {
        id: edges
        Settings.DesktopEdgesPreview {
            width: 1280
            height: 900
            connectedFrame: true
            dockVisible: true
            desktopScale: 1
            railThickness: 10
            innerRadius: 14
            renderedBarHeight: 40
            borderWidth: 1
            cornerRadius: 15
        }
    }

    function test_connectedTopClearance() {
        const state = createTemporaryObject(stateComponent, this, {connector: "DP-2"});
        state.bar = Object.assign({}, state.bar, {connectedFrameBarEdge: "top", spacingDraftSync: true});
        state.appearance = {managementState: "managed", sharedSpacingSyncState: "current"};
        const preview = createTemporaryObject(edges, this, {
            desktop: state, barEdge: state.barEdge, dockEdge: state.dockEdge,
            desktopScale: 0.5, barReservation: 20
        });
        compare(preview.topInset, 24);
        state.preferences = {editingGap: 0};
        compare(preview.topInset, 20);
        state.preferences = {editingGap: 17};
        compare(preview.topInset, 28.5);
        preview.maximized = true;
        compare(preview.topInset, 20);
        preview.maximized = false;
        state.preferences = null;
        compare(preview.topInset, 24);
        state.appearance = {managementState: "unmanaged", sharedSpacingSyncState: "saved"};
        compare(preview.topInset, 20);
        state.appearance = {managementState: "managed", sharedSpacingSyncState: "failed"};
        compare(preview.topInset, 20);
        state.appearance = {managementState: "managed", sharedSpacingSyncState: "current"};
        state.bar = Object.assign({}, state.bar, {spacingDraftSync: false});
        compare(preview.topInset, 20);
    }

    function test_pinnedSettingsHasOneSlot() {
        const dock = createTemporaryObject(edges, this);
        const single = dock.dockLength;
        compare(dock.iconCount, 1);
        dock.dockPins = [{desktopId: "io.github.CoastLineSec.HyprShelld.Settings.desktop"}];
        verify(dock.settingsPinned);
        compare(dock.iconCount, 1);
        compare(dock.dockLength, single);
        dock.dockPins = [{desktopId: "io.github.CoastLineSec.HyprShelld.Files.desktop"}];
        compare(dock.iconCount, 2);
        verify(dock.dockLength > single);
    }

    Component {
        id: desktopPreferences
        Settings.DesktopPreferences {
            width: 656
            height: 736
            property string requested: ""
            onOpenPage: page => requested = page
        }
    }

    function test_customSwatchPreservesSourceAndDiscard() {
        const state = createTemporaryObject(stateComponent, this);
        const page = createTemporaryObject(desktopPreferences, this, {desktop: state});
        const preset = ColorPalette.presets[0];
        const choice = findChild(page, "desktopAccent-" + preset.id);
        const custom = findChild(page, "desktopCustomAccent");
        verify(choice.checked && !custom.visible);
        // A custom seed equal to a preset still belongs to its original source.
        state.colors = {draftDirty: true, draftIssue: "", draft: {source: "custom", preset: preset.id},
            previewPalettes: {dark: {primary: preset.dark}, light: {primary: preset.light}}};
        verify(custom.visible);
        verify(custom.checked && custom.Accessible.checked && !choice.checked);
        compare(custom.shade, choice.shade);
        verify(custom.Accessible.name.includes(page.activeHex));
        verify(custom.Accessible.description.includes("Preview"));
        custom.forceActiveFocus(Qt.TabFocusReason);
        keyClick(Qt.Key_Return);
        compare(page.requested, "colors");
        verify(state.pending);
        state.colors = null;
        verify(!state.pending && choice.checked && !custom.checked && !custom.visible);
        compare(page.accentCaption, "");
        page.visible = false;
    }

    function test_colorDraftNeverPublishes() {
        const state = createTemporaryObject(stateComponent, this);
        const saved = ShellTheme.colorFor("dark", "primary");
        const draft = {draftDirty: true, draftIssue: "", draft: {source: "custom"},
            previewPalettes: {dark: {primary: "#ff83b1"}, light: {companion: "#154979"}}};
        state.colors = draft;
        compare(state.colorFor("dark", "primary"), Qt.color("#ff83b1"));
        compare(state.colorFor("light", "companion"), Qt.color("#154979"));
        compare(state.colorFor("light", "card"), ShellTheme.colorFor("light", "card"));
        compare(ShellTheme.colorFor("dark", "primary"), saved);
        state.colors = Object.assign({}, draft, {draftIssue: "invalid"});
        compare(state.colorFor("dark", "primary"), saved);
        state.colors = Object.assign({}, draft, {draft: {source: "wallpaper"}, resolution: {sourceReady: false}});
        compare(state.colorFor("dark", "primary"), saved);
        state.colors = null;
        compare(state.colorFor("dark", "primary"), saved);
        verify(!state.pending);
    }
}
