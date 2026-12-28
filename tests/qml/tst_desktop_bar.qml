pragma ComponentBehavior: Bound

import QtQuick
import QtTest
import HyprShelld.UI
import "../../src/settings" as Settings

TestCase {
    id: test
    name: "DesktopBarContent"
    when: windowShown

    QtObject {
        id: settings
        property string fontFamily: "Serif"
        property color accent: "#dc1e57"
        property var bar: null
        function colorFor(mode, role) {
            return role === "primary" ? accent : ShellTheme.colorFor(mode, role);
        }
        function themedIcon(name, fallback) {
            return name === "preferences-system" ? ShellTheme.appIcon("Settings") : fallback;
        }
    }

    Component {
        id: sample
        Settings.DesktopBarContent {
            desktop: settings
            width: vertical ? implicitHeight : 1480
            height: vertical ? 1080 : implicitHeight
            screenName: "DP-1"
            configurationAvailable: true
            barHeight: 46
            shellBorderEnabled: true
            shellBorderWidth: 2
            shellBorderRadius: 16
        }
    }

    function init() {
        failOnWarning(/.*/);
        settings.bar = {timeShowSeconds: true, widgetOrder: {
            start: [{id: "sound", factory: "audio", enabled: true},
                    {id: "window", factory: "active-window", enabled: true}],
            center: [{id: "watch", factory: "time", enabled: true, settings: {displayMode: "time"}}],
            end: [{id: "radio", factory: "bluetooth", enabled: false},
                  {id: "plugin", factory: "", enabled: true}]
        }};
    }
    function cleanup() {
        settings.bar = null;
        settings.fontFamily = "Serif";
        settings.accent = "#dc1e57";
    }
    function test_regionOrderAndDraft() {
        const bar = createTemporaryObject(sample, this);
        verify(bar);
        const slot = id => findChild(bar, "desktopBarWidget-" + id);
        tryVerify(() => slot("sound") && slot("window") && slot("window").x > slot("sound").x);
        verify(slot("plugin"));
        verify(!slot("radio"));
        verify(slot("watch").widget.showSeconds);
        verify(!slot("watch").widget.showsDate);
        const saved = settings.bar;
        settings.bar = {previewWidgetOrder: {
            start: saved.widgetOrder.start.slice().reverse(),
            center: [{id: "watch", factory: "time", enabled: true, settings: {displayMode: "date"}}],
            end: []
        }};
        tryVerify(() => slot("window") && slot("sound") && slot("window").x < slot("sound").x);
        verify(slot("watch").widget.showsDate);
        verify(!slot("watch").widget.showsTime);
        verify(!slot("plugin"));
        bar.edge = "right";
        tryCompare(slot("watch"), "uprightOnSide", true);
        settings.bar = saved;
        tryVerify(() => slot("watch") && slot("watch").widget.showsTime);
        verify(slot("plugin"));
        settings.bar = null;
        tryVerify(() => slot("watch") === null && slot("sound") === null);
    }
    function test_brandFitsWithoutWrapping_data() {
        return ["top", "bottom", "left", "right"].map(edge => ({tag: edge}));
    }
    function test_brandFitsWithoutWrapping(data) {
        const bar = createTemporaryObject(sample, this, {edge: data.tag});
        const brand = findChild(bar, "barBrandLabel");
        const slot = findChild(bar, "barBrandSlot");
        const overview = findChild(bar, "barOverviewButton");
        verify(brand && slot && overview);
        compare(brand.lineCount, 1);
        if (bar.vertical)
            bar.barHeight = 24;
        else
            bar.width = 320;
        compare(slot.width, 0);
        verify(brand.Accessible.ignored);
        verify(overview.Accessible.name.includes("HyprShelld"));
        verify(findChild(bar, "configurationStatusIndicator").width > 0);

        if (bar.vertical)
            bar.barHeight = Math.ceil(brand.implicitWidth) + 4;
        else
            bar.width = 1280;
        verify(slot.width > 0);
        compare(brand.lineCount, 1);
        verify(!brand.truncated && !brand.Accessible.ignored);
        compare(brand.Accessible.name, "HyprShelld");
    }
    function test_localPaletteAndTypography() {
        const original = ShellTheme.effectiveMode;
        const bar = createTemporaryObject(sample, this, {mode: original === "light" ? "dark" : "light"});
        verify(bar);
        const label = findChild(bar, "barBrandLabel");
        const clock = findChild(bar, "desktopBarWidget-watch").widget;
        compare(label.color, ShellTheme.colorFor(bar.mode, "onSurface"));
        compare(clock.labelInk, label.color);
        compare(clock.labelFamily, settings.fontFamily);
        compare(clock.dateInk, settings.accent);
        settings.accent = "#28bece";
        settings.fontFamily = "Monospace";
        compare(label.font.family, settings.fontFamily);
        compare(clock.labelFamily, settings.fontFamily);
        compare(clock.dateInk, settings.accent);
        compare(ShellTheme.effectiveMode, original);
        verify(!bar.enabled && !clock.interactive && !clock.clockService);
    }
}
