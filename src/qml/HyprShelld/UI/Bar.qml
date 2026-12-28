import QtQuick
import QtQuick.Controls

Item {
    id: root

    // Settings can render two modes side by side without changing the active theme.
    property color barFill: ShellTheme.floating
    property color frameFill: FrameGeometry.surfaceColor
    property color barBorder: ShellTheme.shellBorder
    property color barDivider: ShellTheme.divider
    property color labelInk: ShellTheme.onSurface
    property color mutedInk: ShellTheme.onSurfaceMuted
    property string labelFamily: ShellTheme.fontFamily

    signal overviewRequested()
    property string edge: "top"
    readonly property bool vertical: FrameGeometry.vertical(edge)
    readonly property Item layoutItem: layout
    required property int barHeight
    required property bool shellBorderEnabled
    required property int shellBorderWidth
    required property int shellBorderRadius
    required property string screenName
    required property bool configurationAvailable
    property Component startComponent
    property Component centerComponent
    property Component endComponent
    property string auxiliaryPlacement: "right"
    property Component auxiliaryEndComponent
    readonly property rect auxiliaryEndRect: Qt.rect(
        renderedBorderWidth + auxiliaryLoader.x,
        renderedBorderWidth + auxiliaryLoader.y,
        auxiliaryLoader.width, auxiliaryLoader.height)
    // Preserve the centered region and the sample button when the Settings
    // preview is narrower than the configured bar.
    readonly property real preferredPreviewLength: {
        const start = (startComponentLoader.item as BarWidgetRegion)?.preferredPreviewLength ?? 0;
        const center = (centerComponentLoader.item as BarWidgetRegion)?.preferredPreviewLength ?? 0;
        const end = (endComponentLoader.item as BarWidgetRegion)?.preferredPreviewLength ?? 0;
        const sample = auxiliaryLoader.active ? auxiliaryLoader.implicitWidth + 10 : 0;
        const brand = vertical ? (brandSlot.fitsRail ? brandLabel.implicitHeight : 0) : brandLabel.implicitWidth;
        const left = 14 + 27 + 10 + brand + 20 + start + (background.sampleLeft ? sample : 0);
        const right = 18 + screenSlot.naturalLength + 20 + end
            + (background.sampleCenter ? center + 10 : background.sampleLeft ? 0 : sample);
        return 2 * (renderedBorderWidth + Math.max(left, right))
            + (background.sampleCenter ? auxiliaryLoader.implicitWidth : center);
    }
    property bool animationsEnabled: true
    property bool attachedToTopEdge: false
    property bool maximized: false
    property bool connectedFrameEnabled: false
    property bool shellDegraded: false
    property string healthSummary: ""
    property bool failureNoticeVisible: false
    property string failureNoticeText: ""

    readonly property int renderedBorderWidth: shellBorderEnabled
        ? Math.max(0, Math.min(20, shellBorderWidth))
        : 0
    readonly property real renderedBodyWidth: Math.max(
        0,
        (vertical ? height : width) - renderedBorderWidth * 2
    )
    readonly property bool squareCorners: maximized || connectedFrameEnabled
    readonly property int renderedCornerRadius: squareCorners ? 0 : Math.floor(Math.min(
        Math.max(0, Math.min(20, shellBorderRadius)),
        renderedBodyWidth / 2,
        barHeight / 2
    ))
    readonly property int renderedOuterCornerRadius:
        squareCorners ? 0 : renderedCornerRadius + renderedBorderWidth
    readonly property int cornerRadius: renderedCornerRadius
    readonly property bool attachStart: attachedToTopEdge && (edge === "top" || edge === "right")
    readonly property bool attachEnd: attachedToTopEdge && !attachStart
    readonly property int renderedTopLeftCornerRadius: attachStart ? 0 : renderedCornerRadius
    readonly property int renderedTopRightCornerRadius: renderedTopLeftCornerRadius
    readonly property int renderedBottomLeftCornerRadius: attachEnd ? 0 : renderedCornerRadius
    readonly property int renderedBottomRightCornerRadius: renderedBottomLeftCornerRadius
    readonly property int renderedOuterTopLeftCornerRadius: attachStart ? 0 : renderedOuterCornerRadius
    readonly property int renderedOuterTopRightCornerRadius: renderedOuterTopLeftCornerRadius
    readonly property int renderedOuterBottomLeftCornerRadius: attachEnd ? 0 : renderedOuterCornerRadius
    readonly property int renderedOuterBottomRightCornerRadius: renderedOuterBottomLeftCornerRadius
    readonly property string accessibleHealthSummary: healthSummary.length > 0
        ? healthSummary
        : qsTr("A HyprShelld component needs attention.")

    implicitHeight: barHeight + renderedBorderWidth * 2
    height: implicitHeight

    Item {
        id: layout
        anchors.centerIn: parent
        width: root.vertical ? root.height : root.width
        height: root.vertical ? root.width : root.height
        rotation: root.vertical ? 90 : 0
    }

    Rectangle {
        parent: layout
        objectName: "barBorderFrame"
        anchors.fill: parent
        visible: root.connectedFrameEnabled || root.renderedBorderWidth > 0
        color: root.connectedFrameEnabled ? root.frameFill : root.barBorder
        radius: root.renderedOuterCornerRadius
        topLeftRadius: root.renderedOuterTopLeftCornerRadius
        topRightRadius: root.renderedOuterTopRightCornerRadius
        bottomLeftRadius: root.renderedOuterBottomLeftCornerRadius
        bottomRightRadius: root.renderedOuterBottomRightCornerRadius

        Behavior on color {
            enabled: root.animationsEnabled && !root.connectedFrameEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
                easing.type: Easing.OutCubic
            }
        }
    }

    Rectangle {
        id: background
        parent: layout
        z: 1
        objectName: "barBackground"
        readonly property real leadingEdge: root.shellDegraded
            ? healthIndicator.x + healthIndicator.width : brandSlot.x + brandSlot.width
        readonly property bool sampleLeft: auxiliaryLoader.active && root.auxiliaryPlacement === "left"
        readonly property bool sampleCenter: auxiliaryLoader.active && root.auxiliaryPlacement === "center"
        readonly property real trailingEdge: sampleLeft || sampleCenter ? screenSlot.x : auxiliaryLoader.x
        anchors {
            fill: parent
            margins: root.renderedBorderWidth
        }
        color: root.connectedFrameEnabled ? "transparent" : root.barFill
        radius: root.renderedCornerRadius
        topLeftRadius: root.renderedTopLeftCornerRadius
        topRightRadius: root.renderedTopRightCornerRadius
        bottomLeftRadius: root.renderedBottomLeftCornerRadius
        bottomRightRadius: root.renderedBottomRightCornerRadius
        border.width: 0

        Behavior on color {
            enabled: root.animationsEnabled && !root.connectedFrameEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
                easing.type: Easing.OutCubic
            }
        }

        Rectangle {
            id: statusIndicator

            objectName: "configurationStatusIndicator"

            anchors {
                left: parent.left
                leftMargin: screenSlot.shortFailureRail ? 4 : 14
                verticalCenter: parent.verticalCenter
            }

            visible: !screenSlot.shortFailureRail
            width: screenSlot.shortFailureRail ? 0 : Math.max(0, Math.min(27, parent.height - 2))
            height: width
            radius: 8
            color: root.configurationAvailable ? "transparent" : ShellTheme.warning
            Image {
                anchors.fill: parent
                anchors.margins: root.configurationAvailable ? 0 : 2
                source: ShellTheme.logo
                mipmap: true
                rotation: root.vertical ? -90 : 0
            }
            AbstractButton {
                id: overview
                objectName: "barOverviewButton"
                anchors.fill: parent
                Accessible.name: brandSlot.width > 0 ? qsTr("Window overview")
                    : qsTr("%1, window overview").arg(brandLabel.text)
                onClicked: root.overviewRequested()
                background: Rectangle {
                    radius: 8
                    color: overview.down ? Qt.alpha(ShellTheme.onSurface, 0.18) : "transparent"
                    border.width: overview.visualFocus ? 2 : 0
                    border.color: ShellTheme.primary
                }
                ToolTip.text: qsTr("Window overview") + (root.screenName ? " · " + root.screenName : "")
                ToolTip.visible: hovered
                ToolTip.delay: 550
            }

            Behavior on color {
                enabled: root.animationsEnabled

                ColorAnimation {
                    duration: ShellTheme.transitionDuration
                    easing.type: Easing.OutCubic
                }
            }
        }

        Loader {
            id: startComponentLoader

            objectName: "barStartComponentSlot"
            active: root.startComponent !== null
            visible: active && !root.failureNoticeVisible
            sourceComponent: root.startComponent
            x: background.sampleLeft ? auxiliaryLoader.x + auxiliaryLoader.width + 10 : background.leadingEdge + 10
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(
                implicitWidth,
                Math.max(
                    0,
                    (background.sampleCenter ? auxiliaryLoader.x : centerComponentLoader.x) - 10 - x
                )
            )
            height: parent.height
        }

        Loader {
            id: centerComponentLoader

            objectName: "barCenterComponentSlot"
            active: root.centerComponent !== null
            visible: active
                && implicitWidth > 0
                && !root.failureNoticeVisible
            sourceComponent: root.centerComponent
            x: background.sampleCenter ? auxiliaryLoader.x + auxiliaryLoader.width + 10 : (parent.width - width) / 2
            anchors.verticalCenter: parent.verticalCenter
            readonly property real spaceAroundCenter: 2 * Math.min(
                parent.width / 2 - startComponentLoader.x - 10,
                background.trailingEdge - 10 - parent.width / 2)
            width: Math.min(implicitWidth, Math.max(0, background.sampleCenter
                ? background.trailingEdge - 10 - x : spaceAroundCenter))
            height: parent.height
        }

        Loader {
            id: endComponentLoader

            objectName: "barEndComponentSlot"
            active: root.endComponent !== null
            visible: active && !root.failureNoticeVisible
            sourceComponent: root.endComponent
            x: background.trailingEdge - 10 - width
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(
                implicitWidth,
                Math.max(
                    0,
                    background.trailingEdge - 10
                        - (centerComponentLoader.x
                            + centerComponentLoader.width + 10)
                )
            )
            height: parent.height
        }

        Loader {
            id: auxiliaryLoader
            objectName: "barAuxiliaryComponentSlot"

            active: root.auxiliaryEndComponent !== null
            visible: active && !root.failureNoticeVisible
            sourceComponent: root.auxiliaryEndComponent
            x: background.sampleLeft ? background.leadingEdge + 10
                : background.sampleCenter ? (parent.width - width) / 2 : screenSlot.x - width - (active ? 10 : 0)
            anchors.verticalCenter: parent.verticalCenter
            readonly property real leftRoom: parent.width / 2 - background.leadingEdge - 20
            readonly property real rightRoom: screenSlot.x - parent.width / 2 - 20
            width: active ? Math.min(implicitWidth, Math.max(0, background.sampleLeft ? leftRoom
                : background.sampleCenter ? 2 * Math.min(leftRoom, rightRoom) : rightRoom)) : 0
            height: parent.height
        }

        Item {
            id: brandSlot
            objectName: "barBrandSlot"

            anchors {
                left: statusIndicator.right
                leftMargin: screenSlot.shortFailureRail ? 0 : 10
                verticalCenter: parent.verticalCenter
            }
            readonly property real sideSpace: Math.max(0, screenSlot.x - x
                - (root.shellDegraded ? healthIndicator.width + 8 : 0)
                - (root.failureNoticeVisible ? failureNotice.preferredSideLength + 12 : 6))
            // The counter-rotated wordmark must fit across the rail in a single line.
            readonly property bool fitsRail: brandLabel.implicitWidth <= height - 4
            width: !root.vertical ? (background.width < 510 ? 0 : brandLabel.implicitWidth + 16)
                : fitsRail && sideSpace >= brandLabel.implicitHeight ? brandLabel.implicitHeight : 0
            height: parent.height
            visible: width > 0
            clip: root.vertical

            Rectangle {
                visible: !root.vertical
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: 1
                height: Math.min(18, parent.height)
                color: root.barDivider
            }
            Text {
                id: brandLabel
                anchors.horizontalCenterOffset: root.vertical ? 0 : -8
                objectName: "barBrandLabel"
                anchors.centerIn: parent
                rotation: root.vertical ? -90 : 0
                text: "HyprShelld"
                wrapMode: Text.NoWrap
                horizontalAlignment: Text.AlignHCenter
                font.family: root.labelFamily
                color: root.labelInk
                font.pixelSize: root.vertical ? 12 : 16
                font.weight: Font.DemiBold
                Accessible.role: Accessible.StaticText
                Accessible.name: text
                Accessible.ignored: brandSlot.width <= 0

                Behavior on color {
                    enabled: root.animationsEnabled

                    ColorAnimation {
                        duration: ShellTheme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }

        Rectangle {
            id: healthIndicator

            objectName: "shellHealthIndicator"
            visible: root.shellDegraded

            anchors {
                left: brandSlot.right
                leftMargin: screenSlot.shortFailureRail ? 0 : 8
                verticalCenter: parent.verticalCenter
            }

            width: Math.min(18, Math.max(14, parent.height - 6))
            height: width
            radius: width / 2
            color: ShellTheme.errorContainer
            border.color: ShellTheme.errorOutline
            border.width: 1

            Behavior on color {
                enabled: root.animationsEnabled

                ColorAnimation {
                    duration: ShellTheme.transitionDuration
                    easing.type: Easing.OutCubic
                }
            }

            Behavior on border.color {
                enabled: root.animationsEnabled

                ColorAnimation {
                    duration: ShellTheme.transitionDuration
                    easing.type: Easing.OutCubic
                }
            }

            Accessible.role: Accessible.Indicator
            Accessible.name: qsTr("HyprShelld needs attention")
            Accessible.description: root.accessibleHealthSummary
            Accessible.ignored: !visible

            Text {
                font.family: root.labelFamily
                objectName: "shellHealthIndicatorGlyph"
                anchors.centerIn: parent
                text: "!"
                rotation: root.vertical ? -90 : 0
                color: ShellTheme.errorContainerForeground
                font.pixelSize: Math.max(10, parent.height - 6)
                font.weight: Font.Bold
                Accessible.ignored: true

                Behavior on color {
                    enabled: root.animationsEnabled

                    ColorAnimation {
                        duration: ShellTheme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }

        Rectangle {
            id: failureNotice

            objectName: "failureNotice"
            readonly property real sideStart: background.leadingEdge + 6
            readonly property real sideEnd: screenSlot.x - 6
            readonly property real sideAvailable: Math.max(0, sideEnd - sideStart)
            readonly property real preferredSideLength: noticeMeasure.implicitHeight + 12
            x: root.vertical ? Math.max(sideStart, Math.min((parent.width - width) / 2, sideEnd - width))
                : (parent.width - width) / 2
            y: (parent.height - height) / 2
            visible: root.failureNoticeVisible
            width: root.vertical ? Math.min(sideAvailable, preferredSideLength)
                : Math.min(parent.width * 0.52, noticeHorizontalMeasure.implicitWidth + 28)
            height: root.vertical ? Math.max(0, parent.height - 2)
                : Math.min(28, Math.max(20, parent.height - 6))
            radius: height / 2
            color: ShellTheme.errorContainer
            border.color: ShellTheme.errorOutline
            border.width: 1

            Behavior on color {
                enabled: root.animationsEnabled
                ColorAnimation {
                    duration: ShellTheme.transitionDuration
                    easing.type: Easing.OutCubic
                }
            }

            Behavior on border.color {
                enabled: root.animationsEnabled
                ColorAnimation {
                    duration: ShellTheme.transitionDuration
                    easing.type: Easing.OutCubic
                }
            }

            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.failureNoticeText
            Accessible.ignored: !visible

            Text {
                id: noticeMeasure
                textFormat: Text.PlainText
                visible: false
                text: noticeLabel.text
                width: Math.max(0, failureNotice.height - 4)
                wrapMode: Text.Wrap
                font: noticeLabel.font
            }

            // The horizontal alert width must not depend on the displayed
            // label's width while an edge change switches its orientation.
            Text {
                id: noticeHorizontalMeasure
                textFormat: Text.PlainText
                visible: false
                text: qsTr("!  %1").arg(root.failureNoticeText)
                font: noticeLabel.font
            }

            FontMetrics {
                id: noticeMetrics
                font: noticeLabel.font
            }

            Text {
                id: noticeLabel
                textFormat: Text.PlainText
                objectName: "failureNoticeLabel"
                anchors.centerIn: parent
                width: root.vertical ? Math.max(0, failureNotice.height - 4)
                    : Math.max(0, failureNotice.width - 24)
                height: root.vertical ? Math.max(0, failureNotice.width - 8)
                    : failureNotice.height
                rotation: root.vertical ? -90 : 0
                text: screenSlot.shortFailureRail ? qsTr("! Error")
                    : root.vertical && root.barHeight <= 56 ? qsTr("! Service error")
                    : qsTr("!  %1").arg(root.failureNoticeText)
                wrapMode: root.vertical ? Text.Wrap : Text.NoWrap
                maximumLineCount: root.vertical ? Math.max(1, Math.floor(height / noticeMetrics.lineSpacing)) : 1
                color: ShellTheme.errorContainerForeground
                font.family: root.labelFamily
                font.pixelSize: root.vertical && root.barHeight <= 28 ? 10 : 12
                font.weight: Font.Medium
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                Accessible.ignored: true

                Behavior on color {
                    enabled: root.animationsEnabled

                    ColorAnimation {
                        duration: ShellTheme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }

        Item {
            id: screenSlot
            objectName: "barScreenSlot"

            anchors {
                right: parent.right
                rightMargin: 18
                verticalCenter: parent.verticalCenter
            }
            readonly property real naturalLength: root.vertical ? screenLabel.implicitHeight : screenLabel.implicitWidth
            // On a very short rail, reserve room for the alert and health marker.
            // The monitor label returns as soon as the transient notice clears.
            readonly property bool shortFailureRail: root.vertical && root.failureNoticeVisible
                && parent.width < 14 + 27 + 10
                    + (root.shellDegraded ? healthIndicator.width + 8 : 0)
                    + 18 + naturalLength + 50
            width: root.screenName.length === 0 || shortFailureRail ? 0 : naturalLength
            height: parent.height
            visible: !shortFailureRail

            FontMetrics {
                id: screenTextMetrics
                font: screenLabel.font
            }

            Text {
                id: fullScreenLabel
                textFormat: Text.PlainText
                visible: false
                width: Math.max(0, screenSlot.height - 4)
                text: root.screenName
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 3
                elide: Text.ElideRight
                font: screenLabel.font
            }

            Text {
                id: screenLabel
                textFormat: Text.PlainText
                objectName: "barScreenLabel"
                anchors.centerIn: parent
                width: root.vertical ? Math.max(0, screenSlot.height - 4) : implicitWidth
                height: implicitHeight
                rotation: root.vertical ? -90 : 0
                text: {
                    if (!root.vertical || !fullScreenLabel.truncated
                            || !/^[\x20-\x7e]+$/.test(root.screenName))
                        return root.screenName;
                    let prefix = root.screenName.slice(0, 2);
                    let suffix = root.screenName.slice(-2);
                    if (screenTextMetrics.advanceWidth(prefix) > Math.max(0, screenSlot.height - 4))
                        prefix = root.screenName.slice(0, 1);
                    if (screenTextMetrics.advanceWidth(suffix) > Math.max(0, screenSlot.height - 4))
                        suffix = root.screenName.slice(-1);
                    return prefix + "\n…\n" + suffix;
                }
                wrapMode: root.vertical ? Text.WrapAnywhere : Text.NoWrap
                maximumLineCount: root.vertical ? 3 : 1
                elide: Text.ElideRight
                horizontalAlignment: Text.AlignHCenter
                font.family: root.labelFamily
                color: root.mutedInk
                font.pixelSize: 12
                Accessible.role: Accessible.StaticText
                Accessible.name: root.screenName

                Behavior on color {
                    enabled: root.animationsEnabled

                    ColorAnimation {
                        duration: ShellTheme.transitionDuration
                        easing.type: Easing.OutCubic
                    }
                }
            }
        }
    }
}
