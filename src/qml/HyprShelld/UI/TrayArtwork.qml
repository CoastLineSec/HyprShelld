pragma ComponentBehavior: Bound

import QtQuick

Item {
    id: root

    required property var entry
    required property var iconResolver
    required property var preferences
    required property string label
    readonly property string tint: preferences?.tint || "none"
    readonly property real strength: tint === "monochrome" ? 1 : (preferences?.tintStrength ?? 70) / 100
    readonly property color ink: tint === "primary" ? ShellTheme.primary
        : tint === "secondary" ? ShellTheme.secondary : ShellTheme.onSurface
    readonly property Image artwork: themed.status === Image.Ready ? themed : bitmap.status === Image.Ready ? bitmap : null
    readonly property bool recolor: !!artwork && tint !== "none" && strength > 0

    objectName: "trayArtwork"
    implicitWidth: 19
    implicitHeight: 19

    Image {
        id: themed
        anchors.fill: parent
        sourceSize: Qt.size(32, 32)
        source: root.entry?.iconName && root.iconResolver ? root.iconResolver(root.entry.iconName) : ""
        fillMode: Image.PreserveAspectFit
        visible: !(effect.item as Item)?.visible
    }
    Image {
        id: bitmap
        anchors.fill: parent
        source: themed.status !== Image.Ready ? root.entry?.iconSource || "" : ""
        sourceSize: Qt.size(32, 32)
        cache: false
        fillMode: Image.PreserveAspectFit
        visible: !(effect.item as Item)?.visible
    }
    Text {
        anchors.centerIn: parent
        visible: !root.artwork
        text: Array.from(root.label.trim())[0]?.toUpperCase() || "?"
        textFormat: Text.PlainText
        font.family: ShellTheme.fontFamily
        font.pixelSize: 15
        font.weight: Font.DemiBold
        color: root.tint === "none" || !root.strength ? ShellTheme.onSurface : root.ink
    }

    // Recolor the resolved image, including theme-provider artwork. A tiny
    // image-backed canvas also works on Qt Quick's software renderer.
    Loader {
        id: effect
        anchors.fill: parent
        active: root.recolor
        sourceComponent: Canvas {
            id: canvas
            readonly property bool light: ShellTheme.isLight
            readonly property string sourceKey: root.artwork?.source.toString() ?? ""
            property string loadedSource: ""
            property bool ready: false
            visible: ready
            onSourceKeyChanged: {
                ready = false;
                if (loadedSource)
                    unloadImage(loadedSource);
                loadedSource = "";
                requestPaint();
            }
            onImageLoaded: Qt.callLater(canvas.requestPaint)
            onLightChanged: requestPaint()
            Connections {
                target: root
                function onInkChanged() { canvas.requestPaint(); }
                function onStrengthChanged() { canvas.requestPaint(); }
                function onTintChanged() { canvas.requestPaint(); }
                function onArtworkChanged() { canvas.requestPaint(); }
            }
            onPaint: {
                // Drawing a QQuickImage directly can give a blank first
                // sample. Wait for this canvas to resolve its own bitmap.
                if (!sourceKey)
                    return;
                if (!loadedSource) {
                    loadedSource = sourceKey;
                    loadImage(sourceKey, Qt.size(32, 32));
                }
                // Cached images load synchronously without imageLoaded.
                if (!isImageLoaded(sourceKey))
                    return;
                // Tint the decoded bitmap once at its own resolution.
                // On fractional Wayland outputs the screen scale may differ
                // from the window scale. Let Qt scale the final drawing.
                const ctx = getContext("2d");
                const source = ctx.createImageData(sourceKey);
                if (!source?.width || !source.height)
                    return;
                // Theme providers can attach a second scale to the image.
                // A fresh destination avoids applying that scale twice.
                const pixels = ctx.createImageData(source.width, source.height);
                const data = source.data;
                const output = pixels.data;
                const mono = root.tint === "monochrome";
                const amount = root.strength;
                const ink = [root.ink.r, root.ink.g, root.ink.b];
                for (let i = 0; i < data.length; i += 4) {
                    output[i + 3] = data[i + 3];
                    if (!data[i + 3])
                        continue;
                    const level = (data[i] * 0.213 + data[i + 1] * 0.715 + data[i + 2] * 0.072) / 255;
                    const gray = level * 175 + (light ? 0 : 80);
                    for (let c = 0; c < 3; ++c) {
                        const shade = 255 * (ink[c] * 0.62 + level * 0.38);
                        output[i + c] = Math.round(mono ? gray : data[i + c] * (1 - amount) + shade * amount);
                    }
                }
                const scale = Math.min(width / pixels.width, height / pixels.height);
                ctx.clearRect(0, 0, width, height);
                ctx.save();
                ctx.translate((width - pixels.width * scale) / 2, (height - pixels.height * scale) / 2);
                ctx.scale(scale, scale);
                ctx.putImageData(pixels, 0, 0, 0, 0, pixels.width, pixels.height);
                ctx.restore();
                ready = true;
            }
        }
    }
}
