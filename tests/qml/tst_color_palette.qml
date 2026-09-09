import QtQuick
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
    function test_defaultsAndLivePaletteReplacement() {
        compare(ShellTheme.primary, "#91a4ff");
        const preferences = {source: "custom", preset: "hsd",
            custom: {light: "#123456", dark: "#abcdef"},
            wallpaper: {source: "default", connector: "", lightPath: "", darkPath: ""},
            overrides: {light: {}, dark: {companion: {rgb: "#112233", opacity: 0.5}}}};
        const result = ColorPalette.resolve(preferences, {});
        verify(result.valid);
        // A draft calculation alone must not publish globally.
        compare(ShellTheme.primary, "#91a4ff");
        provider.palettes = result.palettes;
        compare(ShellTheme.primary, "#abcdef");
        verify(Math.abs(ShellTheme.companion.a - 0.5) < 0.01);
        ShellTheme.previewMode = "light";
        compare(ShellTheme.primary, "#123456");
        for (const role of ColorPalette.roles)
            verify(ShellTheme.colorFor("light", role.id) !== undefined, role.id);
        ShellTheme.paletteProvider = null;
        compare(ShellTheme.primary, "#394fb3");
    }
}
