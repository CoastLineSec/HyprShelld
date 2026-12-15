pragma ComponentBehavior: Bound

import QtTest
import HyprShelld.UI

TestCase {
    name: "KeyboardLayoutCatalog"

    function test_registry() {
        const layouts = KeyboardLayoutCatalog.layouts;
        const base = layouts.find(row => row.code === "us" && row.variant === "");
        verify(base.name.length > 0);
        verify(base.language.includes("eng"));
        verify(layouts.some(row => row.code === "us" && row.variant === "dvorak" && row.name !== base.name));
        verify(layouts.some(row => row.code === "de" && row.variant === ""));
        verify(!layouts.some(row => row.code === "custom"));
        const shortcuts = KeyboardLayoutCatalog.shortcuts;
        verify(shortcuts.some(row => row.id === "grp:alt_shift_toggle"));
        verify(shortcuts.every(row => row.id.startsWith("grp:") && row.name.length > 0));
    }

    function test_combinedKeymap() {
        compare(KeyboardLayoutCatalog.inspect("us,de", "", "", "").error, "");
        const groups = KeyboardLayoutCatalog.inspect("us,de,us", ",,dvorak", "pc105",
            "caps:escape,grp:alt_shift_toggle");
        compare(groups.error, "");
        compare(Array.from(groups.names), ["English (US)", "German", "English (Dvorak)"]);
        compare(KeyboardLayoutCatalog.inspect("us,de,fr,us", "intl,,,dvorak", "", "").error, "");
        for (const [code, variant] of [["us,,de", ""], ["us,de", ",dvorak-missing"],
                ["us", ",dvorak"], ["us,fr,de,gb,us", ",,,,intl"]])
            verify(KeyboardLayoutCatalog.inspect(code, variant, "", "").error.length > 0);
    }

    function test_keyLegends() {
        const us = KeyboardLayoutCatalog.preview("us", "", "", "");
        compare(us.error, "");
        verify(us.name.length > 0);
        compare(us.keys.AD01.base, "q");
        compare(us.keys.AD01.shift, "Q");
        compare(us.keys.AE01.base, "1");
        compare(us.keys.AE01.shift, "!");
        compare(us.keys.SPCE.base, " ");
        const german = KeyboardLayoutCatalog.preview("de", "", "pc105", "grp:alt_shift_toggle");
        compare(german.keys.AD06.base, "z");
        compare(german.keys.AB01.shift, "Y");
        compare(german.keys.AE12.base, "´");
        compare(KeyboardLayoutCatalog.preview("us", "dvorak", "", "").keys.AD01.base, "'");
        compare(KeyboardLayoutCatalog.preview("ru", "", "", "").keys.AD01.base, "й");
    }

    function test_unsupportedDefinitions() {
        for (const [code, variant, model, options] of [
            ["", "", "", ""], ["custom", "", "", ""], ["us", "not_a_variant", "", ""],
            ["us", "", "not_a_model", ""], ["us", "", "", "caps:escape,grp:not_an_option"],
            ["us", "", "", "a".repeat(4097)], ["us+de", "", "", ""], ["us\u0000", "", "", ""]
        ]) {
            const result = KeyboardLayoutCatalog.preview(code, variant, model, options);
            verify(result.error.length > 0);
            compare(Object.keys(result.keys).length, 0);
            verify(KeyboardLayoutCatalog.inspect(code, variant, model, options).error.length > 0);
        }
        verify(KeyboardLayoutCatalog.preview("us,de", "", "", "").error.length > 0);
    }
}
