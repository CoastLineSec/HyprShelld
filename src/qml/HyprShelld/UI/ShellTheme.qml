pragma Singleton

import QtQuick

QtObject {
    id: root

    // Production roots inject their clients; fixtures and independent users
    // retain the same complete native default palette without transport.
    property var appearanceProvider: null
    property var paletteProvider: null
    readonly property AppearanceIdentity identity: AppearanceIdentity {
        // Retain the last validated appearance through a service outage.
        // Availability gates editing, not the font and icons already in use.
        fontFamily: root.appearanceProvider && typeof root.appearanceProvider.fontFamily === "string"
            ? root.appearanceProvider.fontFamily : ""
        iconTheme: root.appearanceProvider && typeof root.appearanceProvider.iconTheme === "string"
            ? root.appearanceProvider.iconTheme : ""
    }
    readonly property string fontFamily: identity.effectiveFontFamily
    readonly property string iconTheme: identity.effectiveIconTheme
    readonly property string controlStyle: {
        const style = appearanceProvider?.controlStyle;
        return style === "fluid" || style === "structured" || style === "precise"
            ? style : "simple";
    }
    readonly property string preference: appearanceProvider
        ? appearanceProvider.appearanceMode : "dark"
    // Non-persistent fixture/preview hook. Production surfaces leave this
    // empty and always resolve from the Config1 preference.
    property string previewMode: ""
    property string applicationId: ""
    readonly property color applicationAccent: applicationId ? appAccent(applicationId) : primary
    readonly property string systemMode:
        Application.styleHints.colorScheme === Qt.Light ? "light" : "dark"
    readonly property string automaticSource:
        appearanceProvider ? appearanceProvider.appearanceAutomationSource : "desktop"
    readonly property string scheduledMode:
        appearanceProvider ? appearanceProvider.scheduledAppearanceMode : ""
    readonly property string automaticMode:
        automaticSource === "desktop" ? systemMode
            : scheduledMode === "light" || scheduledMode === "dark"
                ? scheduledMode : systemMode
    readonly property string effectiveMode:
        previewMode === "light" || previewMode === "dark"
            ? previewMode
            : appearanceProvider && appearanceProvider.available
                && appearanceProvider.effectiveAppearanceSupported
                ? appearanceProvider.effectiveAppearanceMode
                : fallbackMode
    // Compatibility while Config1 is absent or predates shared mode authority.
    readonly property string fallbackMode:
        preference === "automatic" ? automaticMode
                : preference === "light" ? "light" : "dark"
    readonly property bool isLight: effectiveMode === "light"

    readonly property int transitionDuration: 180

    readonly property color sidebar: well
    readonly property color header: colorFor(effectiveMode, "surfaceContainerHighest")
    readonly property color soft: colorFor(effectiveMode, "surfaceContainerHigh")
    readonly property color divider: Qt.alpha(onSurface, isLight ? 0.098 : 0.106)
    readonly property url logo: "qrc:/hyprshelld/hyprshelld-logo.png"
    readonly property var appColors: ({
        "Files": ["#007653", "#39e6af"],
        "Emaild": ["#066ac4", "#53bbff"],
        "Contactsd": ["#7c36cb", "#c493ff"],
        "Calendard": ["#c91d49", "#ff7790"],
        "Notepadd": ["#995900", "#ffca54"],
        "Weather": ["#146cb9", "#66beff"],
        "Clock": ["#b83c0f", "#ff8c5a"],
        "Calculator": ["#6035cf", "#b490ff"],
        "Settings": ["#007882", "#3dddcf"]
    })

    readonly property bool standardAccent: Qt.colorEqual(primary, ColorPalette.defaultPalettes[effectiveMode].primary)
    readonly property color activeStart: standardAccent ? "#16edcb" : primary
    readonly property color activeEnd: standardAccent && Qt.colorEqual(companion, ColorPalette.defaultPalettes[effectiveMode].companion)
        ? "#0ac7e8" : companion
    readonly property color windowFocus: standardAccent ? "#03e3cb" : primary

    function notificationIcon(name) {
        if (typeof name !== "string")
            return "";
        const id = name.replace(/^HyprShelld /, "");
        return appIcon(id) || desktopIcon(name);
    }

    function selection(accent) {
        return Qt.alpha(accent, 0.125);
    }

    function appAccent(id) {
        const pair = appColors[id];
        const defaults = ColorPalette.defaultPalettes[effectiveMode];
        return pair && Qt.colorEqual(primary, defaults.primary)
            ? Qt.color(pair[isLight ? 0 : 1]) : primary;
    }

    function appIcon(id, mode = effectiveMode) {
        if (!Object.prototype.hasOwnProperty.call(appColors, id))
            return "";
        const variant = normalizedMode(mode);
        return "qrc:/hyprshelld/icons/" + variant + "/" + id + "-" + variant + ".png";
    }

    function desktopIcon(desktopId, mode = effectiveMode) {
        const prefix = "io.github.CoastLineSec.HyprShelld.";
        if (!desktopId || !desktopId.startsWith(prefix))
            return "";
        const id = desktopId.slice(prefix.length).replace(/\.desktop$/, "");
        return appIcon(id === "Contacts" ? "Contactsd" : id === "Email" ? "Emaild" : id, mode);
    }

    readonly property color well: root.colorFor(root.effectiveMode, "well")
    readonly property color canvas: root.colorFor(root.effectiveMode, "canvas")
    readonly property color card: root.colorFor(root.effectiveMode, "card")
    readonly property color floating:
        root.colorFor(root.effectiveMode, "floating")
    readonly property color track: root.colorFor(root.effectiveMode, "track")

    readonly property color onBackground:
        root.colorFor(root.effectiveMode, "onBackground")
    readonly property color onSurface:
        root.colorFor(root.effectiveMode, "onSurface")
    readonly property color onSurfaceMuted:
        root.colorFor(root.effectiveMode, "onSurfaceMuted")
    readonly property color onSurfaceDisabled:
        root.colorFor(root.effectiveMode, "onSurfaceDisabled")
    readonly property color outline:
        root.colorFor(root.effectiveMode, "outline")
    readonly property color outlineStrong:
        root.colorFor(root.effectiveMode, "outlineStrong")
    readonly property color shellBorder: ControlMetrics.highContrast ? onSurface : divider
    readonly property color shadow:
        root.colorFor(root.effectiveMode, "shadow")

    readonly property color primary:
        root.colorFor(root.effectiveMode, "primary")
    readonly property color companion:
        root.colorFor(root.effectiveMode, "companion")
    readonly property color secondary:
        root.colorFor(root.effectiveMode, "secondary")
    readonly property color tertiary:
        root.colorFor(root.effectiveMode, "tertiary")
    readonly property color surfaceTint:
        root.colorFor(root.effectiveMode, "surfaceTint")
    readonly property color accentText:
        root.colorFor(root.effectiveMode, "accentText")
    readonly property color primaryForeground:
        root.colorFor(root.effectiveMode, "onPrimary")
    readonly property color primaryContainer:
        root.colorFor(root.effectiveMode, "primaryContainer")
    readonly property color primaryContainerForeground:
        root.colorFor(root.effectiveMode, "onPrimaryContainer")

    readonly property color success:
        root.colorFor(root.effectiveMode, "success")
    readonly property color successContainer:
        root.colorFor(root.effectiveMode, "successContainer")
    readonly property color successContainerForeground:
        root.colorFor(root.effectiveMode, "onSuccessContainer")
    readonly property color successOutline:
        root.colorFor(root.effectiveMode, "successOutline")

    readonly property color warning:
        root.colorFor(root.effectiveMode, "warning")
    readonly property color warningContainer:
        root.colorFor(root.effectiveMode, "warningContainer")
    readonly property color warningContainerForeground:
        root.colorFor(root.effectiveMode, "onWarningContainer")
    readonly property color warningOutline:
        root.colorFor(root.effectiveMode, "warningOutline")

    readonly property color error:
        root.colorFor(root.effectiveMode, "error")
    readonly property color errorContainer:
        root.colorFor(root.effectiveMode, "errorContainer")
    readonly property color errorContainerForeground:
        root.colorFor(root.effectiveMode, "onErrorContainer")
    readonly property color errorOutline:
        root.colorFor(root.effectiveMode, "errorOutline")

    readonly property color info:
        root.colorFor(root.effectiveMode, "info")
    readonly property color infoContainer:
        root.colorFor(root.effectiveMode, "infoContainer")
    readonly property color infoContainerForeground:
        root.colorFor(root.effectiveMode, "onInfoContainer")
    readonly property color infoOutline:
        root.colorFor(root.effectiveMode, "infoOutline")

    readonly property color surfaceHover:
        root.overlay(root.onSurface, 0.07, root.card)
    readonly property color surfacePressed:
        root.overlay(root.onSurface, 0.14, root.card)
    readonly property color neutralButton:
        root.overlay(root.onSurface, 0.10, root.card)
    readonly property color neutralButtonHover:
        root.overlay(root.onSurface, 0.15, root.card)

    function normalizedMode(mode) {
        if (mode === "automatic")
            return root.automaticMode;
        return mode === "light" ? "light" : "dark";
    }

    function overlay(foreground, opacity, background) {
        return Qt.rgba(
            foreground.r * opacity + background.r * (1 - opacity),
            foreground.g * opacity + background.g * (1 - opacity),
            foreground.b * opacity + background.b * (1 - opacity),
            1
        );
    }

    function colorFor(mode, role) {
        const light = root.normalizedMode(mode) === "light";
        const defaults = ColorPalette.defaultPalettes;
        const palettes = root.paletteProvider && root.paletteProvider.palettes
            ? root.paletteProvider.palettes : defaults;
        const colors = light ? palettes.light : palettes.dark;
        const fallback = light ? defaults.light : defaults.dark;
        if (colors && colors[role] !== undefined)
            return Qt.color(colors[role]);
        return Qt.color(fallback[role] !== undefined ? fallback[role] : fallback.onSurface);
    }
}
