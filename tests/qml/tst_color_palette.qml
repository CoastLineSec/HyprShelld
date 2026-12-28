import QtQuick
import QtQuick.Controls
import QtTest
import HyprShelld.UI

TestCase {
    id: test
    name: "ColorPaletteConsumption"
    when: windowShown
    QtObject {
        id: provider
        property var palettes: ColorPalette.defaultPalettes
    }
    Component {
        id: windowComponent
        ApplicationWindow {
            palette: ShellPalette {}
            property alias label: label
            property alias disabledLabel: disabledLabel
            Label { id: label }
            Label { id: disabledLabel; enabled: false }
        }
    }
    function init() {
        failOnWarning(/.*/);
        provider.palettes = ColorPalette.defaultPalettes;
        ShellTheme.paletteProvider = provider;
        ShellTheme.previewMode = "dark";
    }
    function cleanup() {
        ShellTheme.paletteProvider = null;
        ShellTheme.previewMode = "";
    }
    Component {
        id: iconComponent
        Image { sourceSize: Qt.size(48, 48) }
    }

    function test_packagedApplicationArtwork() {
        const icon = createTemporaryObject(iconComponent, test);
        const prefix = "io.github.CoastLineSec.HyprShelld.";
        icon.source = ShellTheme.logo;
        tryCompare(icon, "status", Image.Ready);
        for (const mode of ["light", "dark"]) {
            ShellTheme.previewMode = mode;
            for (const id of ["Files", "Emaild", "Contactsd", "Calendard", "Notepadd",
                              "Weather", "Clock", "Calculator", "Settings"]) {
                const desktopId = id === "Emaild" ? "Email" : id === "Contactsd" ? "Contacts" : id;
                const resource = ShellTheme.desktopIcon(prefix + desktopId + ".desktop");
                compare(resource, ShellTheme.appIcon(id));
                verify(resource.endsWith("/" + id + "-" + mode + ".png"));
                icon.source = resource;
                tryCompare(icon, "status", Image.Ready);
            }
        }
        compare(ShellTheme.desktopIcon("org.example.Files.desktop"), "");
    }

    function test_defaultsAndLivePaletteReplacement() {
        compare(ShellTheme.primary, "#40e1d1");
        const preferences = {source: "custom", preset: "hsd",
            custom: {light: "#123456", dark: "#abcdef"},
            wallpaper: {source: "default", connector: "", lightPath: "", darkPath: ""},
            overrides: {light: {}, dark: {companion: {rgb: "#112233", opacity: 0.5}}}};
        const result = ColorPalette.resolve(preferences, {});
        verify(result.valid);
        // A draft calculation alone must not publish globally.
        compare(ShellTheme.primary, "#40e1d1");
        provider.palettes = result.palettes;
        compare(ShellTheme.primary, "#abcdef");
        verify(Math.abs(ShellTheme.companion.a - 0.5) < 0.01);
        ShellTheme.previewMode = "light";
        compare(ShellTheme.primary, "#123456");
        for (const role of ColorPalette.roles)
            verify(ShellTheme.colorFor("light", role.id) !== undefined, role.id);
        ShellTheme.paletteProvider = null;
        compare(ShellTheme.primary, "#007d84");
    }

    function test_applicationPaletteSeparatesBackgroundAndSurface() {
        const window = createTemporaryObject(windowComponent, test);
        verify(window);
        const result = ColorPalette.resolve({
            source: "custom", preset: "hsd", custom: {light: "#123456", dark: "#223344"},
            wallpaper: {source: "default", connector: "", lightPath: "", darkPath: ""},
            overrides: {light: {}, dark: {
                onBackground: {rgb: "#aaddff", opacity: 1},
                onSurface: {rgb: "#ffeecc", opacity: 1}
            }}
        }, {});
        verify(result.valid, result.error);
        compare(window.label.color, "#f4f5f6");
        provider.palettes = result.palettes;
        compare(window.label.color, "#aaddff");
        compare(window.label.linkColor, ShellTheme.accentText);
        verify(!Qt.colorEqual(window.label.linkColor, ShellTheme.primary));
        for (const group of [window.palette.active, window.palette.inactive]) {
            compare(group.windowText, "#aaddff");
            compare(group.text, "#ffeecc");
            compare(group.buttonText, "#ffeecc");
            compare(group.toolTipText, "#ffeecc");
            compare(group.toolTipBase, ShellTheme.floating);
            compare(group.linkVisited, ShellTheme.accentText);
            compare(group.accent, "#223344");
            compare(group.highlight, "#223344");
            compare(group.highlightedText, ShellTheme.primaryForeground);
        }
        compare(window.disabledLabel.color, ShellTheme.onSurfaceDisabled);
        compare(window.disabledLabel.linkColor, ShellTheme.onSurfaceDisabled);
        compare(window.palette.disabled.buttonText, ShellTheme.onSurfaceDisabled);
        compare(window.palette.disabled.toolTipText, ShellTheme.onSurfaceDisabled);
        compare(window.palette.disabled.highlight, ShellTheme.track);
    }

    function test_runningWindowFollowsWallpaperAndMode() {
        const window = createTemporaryObject(windowComponent, test);
        verify(window);
        const result = ColorPalette.resolve({
            source: "wallpaper", preset: "hsd", custom: {light: "#123456", dark: "#223344"},
            wallpaper: {source: "default", connector: "", lightPath: "", darkPath: ""},
            overrides: {light: {}, dark: {}}
        }, {
            light: {swatches: [{color: {rgb: "#dd4522", opacity: 1}, population: 100}]},
            dark: {swatches: [{color: {rgb: "#228833", opacity: 1}, population: 100}]}
        });
        verify(result.valid && result.sourceReady, result.error || result.sourceError);
        provider.palettes = result.palettes;
        for (const mode of ["dark", "light", "dark"]) {
            ShellTheme.previewMode = mode;
            const colors = result.palettes[mode];
            compare(window.palette.window, Qt.color(colors.canvas));
            compare(window.palette.highlight, Qt.color(colors.primary));
            compare(window.label.linkColor, Qt.color(colors.accentText));
            compare(window.palette.disabled.highlight, Qt.color(colors.track));
            compare(window.disabledLabel.color, Qt.color(colors.onSurfaceDisabled));
        }
        ShellTheme.paletteProvider = null;
        compare(window.palette.highlight, "#40e1d1");
    }
}
