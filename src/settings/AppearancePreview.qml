pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import HyprShelld.UI
import QtQuick.Layouts

Control {
    id: root
    property var desktop: null
    property var gapsIn: desktop?.gapsIn ?? null
    property var gapsOut: desktop?.gapsOut ?? null
    readonly property color accent: tone("primary")
    readonly property color companion: tone("companion")
    readonly property color ink: tone("onSurface")
    readonly property color windowColor: tone("canvas")
    readonly property color shadowColor: tone("shadow")
    font.family: desktop?.fontFamily ?? ShellTheme.fontFamily

    function tone(role: string): color {
        return desktop ? desktop.colorFor(ShellTheme.effectiveMode, role)
                       : ShellTheme.colorFor(ShellTheme.effectiveMode, role);
    }

    property int borderSize: 1
    property int rounding: 0
    property real roundingPower: 2
    property bool blurEnabled: true
    property bool shadowEnabled: true
    property int shadowRange: 4
    property int shadowRenderPower: 3
    property bool shadowSharp: false
    property real shadowOffsetX: 0
    property real shadowOffsetY: 0
    property real shadowScale: 1
    property bool glowEnabled: false
    property int glowRange: 10
    property int glowRenderPower: 3
    property bool borderPartOfWindow: true
    property bool dimInactive: false
    property real dimStrength: 0.5
    property real activeOpacity: 1
    property real inactiveOpacity: 1
    property real fullscreenOpacity: 1
    property bool dimModal: true
    property real dimSpecial: 0.2
    property real dimAround: 0.4
    property int blurSize: 8
    property int blurPasses: 1
    property bool blurIgnoreOpacity: true
    property bool blurOptimizations: true
    property bool blurXray: false
    property real blurBrightness: 1
    property real blurContrast: 0.8916
    property real blurNoise: 0.0117
    property real blurVibrancy: 0.1696
    property real blurVibrancyDarkness: 0
    property bool blurSpecial: false
    property bool blurPopups: false
    property real blurPopupsIgnoreAlpha: 0.2
    property bool blurInputMethods: false
    property real blurInputMethodsIgnoreAlpha: 0.2
    property bool animationsEnabled: true
    property string layoutMode: "dwindle"
    property bool resizeOnBorder: false
    property bool snapEnabled: false
    property bool compact: false
    property string summaryMode: "appearance"
    property bool fallbackLayout: false
    property bool abbreviated: false
    signal detailsRequested()
    property string motionButtonObjectName: "toggleAppearanceMotionButton"
    property bool motionPaused: false
    property real motionProgress: 0
    property string motionPhase: "resting"
    readonly property real minimumTargetSize: 44
    readonly property bool motionRunning: motionLoop.running && !motionLoop.paused
    // Scale around the center of each moving window. Invalid draft text
    // must not introduce NaN into the scene graph.
    readonly property real previewShadowScale: Number.isFinite(root.shadowScale) ? root.shadowScale : 1
    readonly property real effectiveDimStrength: typeof root.dimStrength === "number" && Number.isFinite(root.dimStrength) ? Math.max(0, Math.min(1, root.dimStrength)) : 0
    readonly property real effectiveActiveOpacity: root.boundedUnitValue(root.activeOpacity)
    readonly property real effectiveInactiveOpacity: root.boundedUnitValue(root.inactiveOpacity)
    readonly property real effectiveFullscreenOpacity: root.boundedUnitValue(root.fullscreenOpacity)
    readonly property real effectiveDimSpecial: root.boundedUnitValue(root.dimSpecial)
    readonly property real effectiveDimAround: root.boundedUnitValue(root.dimAround)
    readonly property real effectiveBlurPopupsIgnoreAlpha: root.boundedUnitValue(root.blurPopupsIgnoreAlpha)
    readonly property real effectiveBlurInputMethodsIgnoreAlpha: root.boundedUnitValue(root.blurInputMethodsIgnoreAlpha)
    readonly property string motionStory: {
        if (root.layoutMode === "master")
            return "master-stack";
        if (root.layoutMode === "scrolling")
            return "scrolling-strip";
        if (root.layoutMode === "monocle")
            return "monocle-replace";
        return "dwindle-split";
    }
    readonly property string motionStatus: {
        if (!root.animationsEnabled)
            return qsTr("off");
        return root.motionPaused ? qsTr("paused") : qsTr("playing");
    }

    readonly property string layoutName: {
        if (root.layoutMode === "master")
            return qsTr("Master");
        if (root.layoutMode === "scrolling")
            return qsTr("Scrolling");
        if (root.layoutMode === "monocle")
            return qsTr("Monocle");
        return qsTr("Dwindle");
    }
    readonly property string accessibleSummary: {
        if (root.fallbackLayout)
            return qsTr("Layout example. Window settings are unavailable. Using the shell’s border and spacing preferences.");
        if (root.summaryMode === "windows") {
            return qsTr("Illustrative preview. %1 layout. Border resizing %2. Floating-window snapping %3. Motion %4.").arg(root.layoutName).arg(root.resizeOnBorder ? qsTr("on") : qsTr("off")).arg(root.snapEnabled ? qsTr("on") : qsTr("off")).arg(root.motionStatus);
        }
        return qsTr("Illustrative preview in a representative %41 layout. Border thickness %1. Corner radius %2. Window corner power %3. Blur %4. Shadows %5. Shadow range %6. Soft-shadow falloff power %7. Sharp shadow edges %8. Shadow scale %9. Horizontal shadow offset %10. Vertical shadow offset %11. Visible borders included in window-shadow bounds %12. Inactive-window dimming %13. Dimming strength %14. Active-window opacity %15. Inactive-window opacity %16. True-fullscreen opacity %17. Modal-parent dimming %18. Special-workspace dimming %19. Dim-around strength %20. Blur size %21. Blur passes %22. Blur ignores opacity %23. Optimized blur path %24. X-ray blur %25. Blur brightness %26. Blur contrast %27. Blur noise %28. Blur vibrancy %29. Dark-area vibrancy %30. Special-workspace blur %31. Popup blur %32. Popup ignore-alpha threshold %33. Input-method blur %34. Input-method ignore-alpha threshold %35. Animations %36. Motion %37. Inner window glow %38. Glow range %39. Glow falloff power %40.").arg(root.borderSize).arg(root.rounding).arg(root.exactSummaryValue(root.roundingPower)).arg(root.blurEnabled ? qsTr("on") : qsTr("off")).arg(root.shadowEnabled ? qsTr("on") : qsTr("off")).arg(root.shadowRange).arg(root.shadowRenderPower).arg(root.shadowSharp ? qsTr("on") : qsTr("off")).arg(root.exactSummaryValue(root.shadowScale)).arg(root.exactSummaryValue(root.shadowOffsetX)).arg(root.exactSummaryValue(root.shadowOffsetY)).arg(root.borderPartOfWindow ? qsTr("on") : qsTr("off")).arg(root.dimInactive ? qsTr("on") : qsTr("off")).arg(root.effectiveDimStrength.toFixed(2)).arg(root.effectiveActiveOpacity.toFixed(2)).arg(root.effectiveInactiveOpacity.toFixed(2)).arg(root.effectiveFullscreenOpacity.toFixed(2)).arg(root.dimModal ? qsTr("on") : qsTr("off")).arg(root.effectiveDimSpecial.toFixed(2)).arg(root.effectiveDimAround.toFixed(2)).arg(root.blurSize).arg(root.blurPasses).arg(root.blurIgnoreOpacity ? qsTr("on") : qsTr("off")).arg(root.blurOptimizations ? qsTr("on") : qsTr("off")).arg(root.blurXray ? qsTr("on") : qsTr("off")).arg(root.exactSummaryValue(root.blurBrightness)).arg(root.exactSummaryValue(root.blurContrast)).arg(root.exactSummaryValue(root.blurNoise)).arg(root.exactSummaryValue(root.blurVibrancy)).arg(root.exactSummaryValue(root.blurVibrancyDarkness)).arg(root.blurSpecial ? qsTr("on") : qsTr("off")).arg(root.blurPopups ? qsTr("on") : qsTr("off")).arg(root.effectiveBlurPopupsIgnoreAlpha.toFixed(2)).arg(root.blurInputMethods ? qsTr("on") : qsTr("off")).arg(root.effectiveBlurInputMethodsIgnoreAlpha.toFixed(2)).arg(root.animationsEnabled ? qsTr("on") : qsTr("off")).arg(root.motionStatus).arg(root.glowEnabled ? qsTr("on") : qsTr("off")).arg(root.glowRange).arg(root.glowRenderPower).arg(root.layoutName);
    }

    implicitHeight: abbreviated ? (compact ? 150 : 182) : compact ? 250 : 330

    function boundedUnitValue(value) {
        return typeof value === "number" && Number.isFinite(value) ? Math.max(0, Math.min(1, value)) : 0;
    }

    function exactSummaryValue(value) {
        if (typeof value !== "number" || !Number.isFinite(value))
            return qsTr("invalid draft");
        return String(Object.is(value, -0) ? 0 : value);
    }

    function synchronizeMotion(restart) {
        if (restart) {
            motionLoop.stop();
            root.motionProgress = 0;
            root.motionPhase = root.animationsEnabled ? "resting" : "off";
        }

        if (!root.visible || !root.animationsEnabled) {
            motionLoop.stop();
            root.motionProgress = 0;
            root.motionPhase = root.animationsEnabled ? "resting" : "off";
            return;
        }

        if (root.motionPaused) {
            if (motionLoop.running)
                motionLoop.pause();
            return;
        }

        if (motionLoop.running) {
            if (motionLoop.paused)
                motionLoop.resume();
            return;
        }

        motionLoop.start();
    }

    function toggleMotion() {
        if (root.animationsEnabled)
            root.motionPaused = !root.motionPaused;
    }

    onAnimationsEnabledChanged: root.synchronizeMotion(true)
    onLayoutModeChanged: root.synchronizeMotion(true)
    onMotionPausedChanged: root.synchronizeMotion(false)
    onVisibleChanged: root.synchronizeMotion(true)

    Component.onCompleted: root.synchronizeMotion(true)

    SequentialAnimation {
        id: motionLoop

        loops: Animation.Infinite

        ScriptAction {
            script: {
                root.motionProgress = 0;
                root.motionPhase = "opening";
            }
        }

        NumberAnimation {
            target: root
            property: "motionProgress"
            from: 0
            to: 1
            duration: 480
            easing.type: Easing.OutCubic
        }

        ScriptAction {
            script: root.motionPhase = "settled"
        }

        PauseAnimation {
            duration: 1550
        }

        ScriptAction {
            script: root.motionPhase = "closing"
        }

        NumberAnimation {
            target: root
            property: "motionProgress"
            from: 1
            to: 0
            duration: 380
            easing.type: Easing.InOutCubic
        }

        ScriptAction {
            script: root.motionPhase = "resting"
        }

        PauseAnimation {
            duration: 1200
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 10

        Rectangle {
            id: stage

            objectName: "appearancePreviewStage"
            // This is a magnified layout demo. Project each edge independently
            // and bound signed per-workspace overrides so both tiles remain legible.
            readonly property real scaleX: Math.min(1, width / Math.max(1, root.desktop?.displayWidth ?? 1920))
            readonly property real scaleY: Math.min(1, backdrop.height / Math.max(1, root.desktop?.displayHeight ?? 1080))
            readonly property real detailScale: Math.max(0.35, Math.min(scaleX, scaleY))
            function gap(value, extent) {
                const pixels = Number(value);
                return Number.isFinite(pixels)
                    ? Math.max(-extent * 0.12, Math.min(pixels * detailScale, extent * 0.24)) : 0;
            }
            readonly property real windowAreaLeft: root.gapsOut ? gap(root.gapsOut[3], width) : width * 0.07
            readonly property real windowAreaRight: root.gapsOut ? width - gap(root.gapsOut[1], width) : width * 0.93
            readonly property real windowAreaWidth: windowAreaRight - windowAreaLeft
            readonly property real windowAreaTop: backdrop.y + (root.gapsOut ? gap(root.gapsOut[0], backdrop.height) : 12)
            readonly property real windowAreaHeight: Math.max(0, height - windowAreaTop
                - (root.gapsOut ? gap(root.gapsOut[2], backdrop.height) : 12))
            readonly property real windowGap: root.gapsIn
                ? gap(root.gapsIn[1], windowAreaWidth) + gap(root.gapsIn[3], windowAreaWidth)
                : Math.max(8, Math.round(width * 0.02))
            readonly property real stackGap: root.gapsIn
                ? gap(root.gapsIn[0], windowAreaHeight) + gap(root.gapsIn[2], windowAreaHeight) : windowGap
            readonly property real halfWindowWidth: Math.max(0, (windowAreaWidth - windowGap) / 2)
            readonly property real masterWidth: halfWindowWidth * 1.1
            readonly property real masterStackWidth: halfWindowWidth * 0.9
            readonly property real masterStackTileHeight: Math.max(0, (windowAreaHeight - stackGap) / 2)
            readonly property real lineWidth: root.borderSize > 0 ? Math.max(1, Math.round(root.borderSize * detailScale)) : 0
            readonly property real shadowX: Number.isFinite(root.shadowOffsetX) ? root.shadowOffsetX * scaleX : 0
            readonly property real shadowY: Number.isFinite(root.shadowOffsetY) ? root.shadowOffsetY * scaleY : 0
            readonly property real scrollingAreaTop: windowAreaTop
            readonly property real scrollingAreaHeight: windowAreaHeight
            readonly property real scrollingTravel: halfWindowWidth + windowGap
            readonly property real dwindleAreaLeft: windowAreaLeft
            readonly property real dwindleAreaRight: windowAreaRight
            readonly property real dwindleAreaWidth: windowAreaWidth
            readonly property real dwindleGap: windowGap
            readonly property real dwindleTileWidth: halfWindowWidth

            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.minimumHeight: root.abbreviated ? 0 : root.compact ? 160 : 240
            radius: 14
            color: root.tone("well")
            border.color: root.tone("outline")
            clip: true
            Accessible.ignored: true

            DesktopBackdrop {
                id: backdrop
                objectName: "appearancePreviewBackdrop"
                anchors {
                    top: toolbar.bottom
                    bottom: parent.bottom
                    left: parent.left
                    right: parent.right
                }
                wallpaper: root.desktop?.wallpaper ?? null
                displayWidth: root.desktop?.displayWidth ?? width
                displayHeight: root.desktop?.displayHeight ?? height
                fallback: stage.color
            }

            Rectangle {
                id: toolbar
                width: parent.width
                height: buttons.implicitHeight + 4
                color: root.tone("card")
                z: 1

                RowLayout {
                    id: buttons
                    anchors {
                        fill: parent
                        leftMargin: 12
                        rightMargin: 4
                    }
                    Label {
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        text: qsTr("%1 · Layout demo").arg(root.layoutName)
                        color: root.ink
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        elide: Text.ElideRight
                    }

                    ShellAction {
                        visible: !!root.desktop && root.summaryMode === "appearance"
                        glyph: "circle-help"
                        hint: root.abbreviated ? qsTr("Show layout details") : qsTr("Hide layout details")
                        onClicked: root.detailsRequested()
                    }
                    ShellButton {
                        objectName: root.motionButtonObjectName
                        implicitHeight: Math.max(root.minimumTargetSize, implicitBackgroundHeight, implicitContentHeight + topPadding + bottomPadding)
                        text: !root.animationsEnabled ? qsTr("Motion off") : root.motionPaused ? qsTr("Play motion") : qsTr("Pause motion")
                        enabled: root.animationsEnabled
                        Accessible.name: !root.animationsEnabled ? qsTr("Illustrative window motion is off") : root.motionPaused ? qsTr("Play the illustrative window motion") : qsTr("Pause the illustrative window motion")

                        onClicked: root.toggleMotion()
                    }
                }
            }

            Rectangle {
                id: snapGuideVertical

                objectName: "appearancePreviewSnapGuide"
                visible: root.snapEnabled
                width: 2
                height: backdrop.height
                x: Math.round(stage.width / 2)
                y: backdrop.y
                color: Qt.alpha(root.accent, 0.72)
                Accessible.ignored: true
            }

            Rectangle {
                visible: root.snapEnabled
                width: stage.width - 32
                height: 2
                x: 16
                y: backdrop.y + Math.round(backdrop.height / 2)
                color: Qt.alpha(root.accent, 0.72)
                Accessible.ignored: true
            }

            Rectangle {
                id: secondaryShadow
                transform: Translate { x: stage.shadowX; y: stage.shadowY }
                scale: root.previewShadowScale

                objectName: "appearancePreviewSecondaryShadow"
                visible: root.shadowEnabled && secondaryWindow.visible
                x: secondaryWindow.x + 7
                y: secondaryWindow.y + 8
                width: secondaryWindow.width
                height: secondaryWindow.height
                radius: secondaryWindow.radius
                color: root.shadowColor
                opacity: secondaryWindow.opacity
                Accessible.ignored: true
            }

            Rectangle {
                id: secondaryWindow

                objectName: "appearancePreviewSecondaryWindow"
                visible: root.layoutMode === "master" || root.layoutMode === "scrolling"
                x: {
                    if (root.layoutMode === "scrolling")
                        return stage.windowAreaLeft + stage.scrollingTravel * (1 - root.motionProgress);
                    return stage.windowAreaLeft + stage.masterWidth + stage.windowGap;
                }
                y: root.layoutMode === "scrolling" ? stage.scrollingAreaTop : stage.windowAreaTop
                width: root.layoutMode === "scrolling" ? stage.halfWindowWidth : stage.masterStackWidth
                height: root.layoutMode === "master" ? stage.windowAreaHeight - (stage.windowAreaHeight - stage.masterStackTileHeight) * root.motionProgress : stage.scrollingAreaHeight
                radius: Math.max(0, Math.min(width / 2, height / 2, root.rounding))
                color: Qt.alpha(root.windowColor, root.blurEnabled ? 0.82 : 1)
                border.width: Math.min(stage.lineWidth, Math.max(0, Math.floor(Math.min(width, height) / 2)))
                border.color: root.borderSize > 0 ? root.tone("outlineStrong") : "transparent"
                opacity: root.effectiveInactiveOpacity
                Accessible.ignored: true

                Rectangle {
                    anchors {
                        fill: parent
                        margins: 12
                    }
                    radius: Math.max(0, parent.radius - 6)
                    color: Qt.alpha(root.tone("card"), root.blurEnabled ? 0.66 : 1)
                }
            }

            Rectangle {
                id: activeShadow
                objectName: "appearancePreviewActiveShadow"
                transform: Translate { x: stage.shadowX; y: stage.shadowY }
                scale: root.previewShadowScale

                visible: root.shadowEnabled
                x: activeWindow.x + 8
                y: activeWindow.y + 9
                width: activeWindow.width
                height: activeWindow.height
                radius: activeWindow.radius
                color: root.shadowColor
                opacity: activeWindow.opacity
                Accessible.ignored: true
            }

            Rectangle {
                id: activeWindow

                objectName: "appearancePreviewActiveWindow"
                x: {
                    if (root.layoutMode === "scrolling")
                        return stage.windowAreaLeft - stage.scrollingTravel * root.motionProgress;
                    if (root.layoutMode === "dwindle")
                        return stage.dwindleAreaLeft;
                    return stage.windowAreaLeft;
                }
                y: root.layoutMode === "scrolling" ? stage.scrollingAreaTop : stage.windowAreaTop
                width: {
                    if (root.layoutMode === "dwindle")
                        return stage.dwindleAreaWidth - (stage.dwindleAreaWidth - stage.dwindleTileWidth) * root.motionProgress;
                    if (root.layoutMode === "master")
                        return stage.masterWidth;
                    if (root.layoutMode === "scrolling")
                        return stage.halfWindowWidth;
                    if (root.layoutMode === "monocle")
                        return stage.windowAreaWidth;
                    return stage.width * 0.47;
                }
                height: root.layoutMode === "scrolling" ? stage.scrollingAreaHeight : stage.windowAreaHeight
                radius: Math.max(0, Math.min(width / 2, height / 2, root.rounding))
                color: Qt.alpha(root.windowColor, root.blurEnabled ? 0.88 : 1)
                border.width: Math.min(stage.lineWidth, Math.max(0, Math.floor(Math.min(width, height) / 2)))
                border.color: root.borderSize > 0 ? root.accent : "transparent"
                opacity: {
                    if (root.layoutMode === "dwindle") {
                        return root.effectiveActiveOpacity + (root.effectiveInactiveOpacity - root.effectiveActiveOpacity) * root.motionProgress;
                    }
                    if (root.layoutMode === "monocle" || root.layoutMode === "scrolling") {
                        return (1 - root.motionProgress) * root.effectiveActiveOpacity;
                    }
                    return root.effectiveActiveOpacity;
                }

                Rectangle {
                    anchors {
                        fill: parent
                        margins: 14
                    }
                    radius: Math.max(0, parent.radius - 7)
                    color: ShellTheme.overlay(root.accent, 0.08, root.tone("card"))

                    ColumnLayout {
                        anchors {
                            fill: parent
                            margins: 12
                        }
                        spacing: 7

                        Rectangle {
                            Layout.preferredWidth: Math.max(30, parent.width * 0.62)
                            Layout.preferredHeight: 7
                            radius: 4
                            color: root.accent
                        }

                        Rectangle {
                            Layout.preferredWidth: Math.max(24, parent.width * 0.42)
                            Layout.preferredHeight: 5
                            radius: 3
                            color: root.tone("onSurfaceMuted")
                        }

                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }

                Rectangle {
                    objectName: "appearancePreviewInactiveDimOverlay"
                    anchors.fill: parent
                    radius: parent.radius
                    color: "black"
                    opacity: root.dimInactive ? root.effectiveDimStrength * root.motionProgress : 0
                    Accessible.ignored: true
                }

                Repeater {
                    model: root.resizeOnBorder ? 4 : 0

                    Rectangle {
                        required property int index

                        width: 7
                        height: 7
                        radius: 2
                        color: root.ink
                        x: index % 2 === 0 ? -3 : activeWindow.width - 4
                        y: index < 2 ? -3 : activeWindow.height - 4
                        Accessible.ignored: true
                    }
                }
            }

            Rectangle {
                id: spawnedShadow
                objectName: "appearancePreviewSpawnedShadow"
                transform: Translate { x: stage.shadowX; y: stage.shadowY }

                visible: root.shadowEnabled && spawnedWindow.opacity > 0
                x: spawnedWindow.x + 8
                y: spawnedWindow.y + 9
                width: spawnedWindow.width
                height: spawnedWindow.height
                radius: spawnedWindow.radius
                color: root.shadowColor
                opacity: spawnedWindow.opacity * 0.9
                scale: spawnedWindow.scale * root.previewShadowScale
                Accessible.ignored: true
            }

            Rectangle {
                id: spawnedWindow

                objectName: "appearancePreviewSpawnedWindow"
                x: {
                    if (root.layoutMode === "master")
                        return stage.windowAreaLeft + stage.masterWidth + stage.windowGap;
                    if (root.layoutMode === "scrolling")
                        return stage.windowAreaLeft + stage.scrollingTravel * (2 - root.motionProgress);
                    if (root.layoutMode === "monocle")
                        return stage.windowAreaLeft;
                    return activeWindow.x + activeWindow.width + stage.dwindleGap;
                }
                y: {
                    if (root.layoutMode === "master")
                        return secondaryWindow.y + secondaryWindow.height + stage.stackGap;
                    return root.layoutMode === "scrolling" ? stage.scrollingAreaTop : stage.windowAreaTop;
                }
                width: {
                    if (root.layoutMode === "scrolling")
                        return stage.halfWindowWidth;
                    if (root.layoutMode === "monocle")
                        return stage.windowAreaWidth;
                    if (root.layoutMode === "dwindle")
                        return stage.dwindleTileWidth;
                    return stage.masterStackWidth;
                }
                height: {
                    if (root.layoutMode === "master")
                        return stage.masterStackTileHeight;
                    return root.layoutMode === "scrolling" ? stage.scrollingAreaHeight : stage.windowAreaHeight;
                }
                radius: Math.max(0, Math.min(width / 2, height / 2, root.rounding))
                color: Qt.alpha(root.windowColor, root.blurEnabled ? 0.9 : 1)
                border.width: Math.min(stage.lineWidth, Math.max(0, Math.floor(Math.min(width, height) / 2)))
                border.color: root.borderSize > 0 ? root.companion : "transparent"
                opacity: root.motionProgress * root.effectiveActiveOpacity
                scale: root.layoutMode === "monocle" ? 1 : 0.90 + 0.10 * root.motionProgress
                Accessible.ignored: true

                Rectangle {
                    anchors {
                        fill: parent
                        margins: 13
                    }
                    radius: Math.max(0, parent.radius - 7)
                    color: ShellTheme.overlay(root.companion, 0.10, root.tone("card"))

                    ColumnLayout {
                        anchors {
                            fill: parent
                            margins: 11
                        }
                        spacing: 7

                        Rectangle {
                            Layout.preferredWidth: Math.max(24, parent.width * 0.56)
                            Layout.preferredHeight: 7
                            radius: 4
                            color: root.companion
                        }

                        Rectangle {
                            Layout.preferredWidth: Math.max(20, parent.width * 0.38)
                            Layout.preferredHeight: 5
                            radius: 3
                            color: root.tone("onSurfaceMuted")
                        }

                        Item {
                            Layout.fillHeight: true
                        }
                    }
                }
            }
        }

        Label {
            objectName: "appearancePreviewSummary"
            visible: !root.abbreviated
            Layout.fillWidth: true
            text: root.accessibleSummary
            color: root.palette.placeholderText
            font.pixelSize: 11
            wrapMode: Text.Wrap
            maximumLineCount: root.width < 700 ? 4 : 5
            elide: Text.ElideRight
            textFormat: Text.PlainText
            Accessible.name: text
        }
    }
}
