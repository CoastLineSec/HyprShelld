pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.Client
import HyprShelld.UI

// Share one pair of bounded thumbnails across the Settings window. Reading an
// assignment never selects a file, advances a rotation or activates a service.
QtObject {
    id: root

    required property var configuration
    required property var runtime
    property var draft: null
    property string connector: ""
    property bool active: true

    readonly property var saved: configuration?.available && configuration.wallpaperSupported
        ? configuration.wallpaperSettings : null
    readonly property var settings: draft ?? saved
    readonly property bool managed: settings?.enabled === true
    readonly property bool current: !!saved && runtime?.available === true
        && runtime.revisionToken === configuration.revisionToken
    readonly property string key: connector && Object.prototype.hasOwnProperty.call(settings?.outputs ?? {}, connector)
        ? connector : ""
    readonly property var assignment: key ? settings.outputs[key] : settings?.default ?? null
    readonly property var output: current && !draft && key
        ? (runtime.outputs ?? []).find(row => row.name === key) ?? null : null

    function selection(mode) {
        if (!active || !managed || !assignment)
            return { path: "", fit: "cover" };

        // Only the currently applied mode can have an accepted fallback.
        const fallback = output?.status === "fallback" && settings.default
            && mode === configuration.effectiveAppearanceMode;
        const source = fallback ? settings.default : assignment;
        const name = fallback ? "" : key;
        const fit = source.fit ?? "cover";
        if (source.mode === "appearance")
            return { path: (mode === "light" ? source.lightPath : source.darkPath) || "", fit };
        if (source.mode === "rotation") {
            const previous = name ? saved?.outputs?.[name] : saved?.default;
            const rotation = current && previous?.mode === "rotation"
                && previous.rotation?.folder === source.rotation?.folder
                ? (runtime.rotations ?? []).find(row => row.name === name) : null;
            // The coordinator exposes the last accepted path even when a
            // subsequent step is pending or failed. Keep the same desktop.
            return { path: rotation?.path || "", fit };
        }
        return { path: source.path || "", fit };
    }

    readonly property var light: selection("light")
    readonly property var dark: selection("dark")
    readonly property bool shared: light.path === dark.path
    readonly property WallpaperThumbnail first: WallpaperThumbnail { path: root.light.path }
    readonly property WallpaperThumbnail second: WallpaperThumbnail { path: root.shared ? "" : root.dark.path }
    readonly property url lightSource: first.source
    readonly property url darkSource: shared ? first.source : second.source
    readonly property size lightSize: first.imageSize
    readonly property size darkSize: shared ? first.imageSize : second.imageSize
    readonly property url source: ShellTheme.isLight ? lightSource : darkSource
    readonly property size imageSize: ShellTheme.isLight ? lightSize : darkSize
    readonly property string fit: ShellTheme.isLight ? light.fit : dark.fit
    readonly property bool ready: source.toString().length > 0
}
