pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Shapes

Item {
    id: root

    required property var workspaces
    required property bool available
    required property string outputName
    property bool vertical: false
    property bool showIdentifiers: true
    property bool showNames: false
    property bool showApplications: false
    property int maximumApplications: 3
    property string scrollMode: "disabled"
    property bool interactive: true
    property bool keyboardNavigationEnabled: true
    property bool animationsEnabled: !ControlMetrics.active || ControlMetrics.motionEnabled
    property real wheelAccumulator: 0
    property bool wheelCoolingDown: false
    property Item activeIndicator: null

    signal workspaceRequested(var workspaceId)
    signal applicationRequested(var workspaceId, string activationKey)
    signal workspaceStepRequested(int direction)

    readonly property int effectiveMaximumApplications: Math.max(
        1,
        Math.min(5, maximumApplications)
    )
    readonly property bool compactSelection: ControlMetrics.simple && !ControlMetrics.highContrast
    readonly property bool solidSelection: ControlMetrics.active && ControlMetrics.fluid && !ControlMetrics.highContrast
    readonly property color activeFillColor: solidSelection ? ShellTheme.primary : ShellTheme.primaryContainer
    readonly property color activeEdgeColor: ControlMetrics.highContrast ? ShellTheme.onSurface : ShellTheme.primary
    readonly property color strongTextColor: ShellTheme.primaryContainerForeground
    readonly property color occupiedRingColor: ShellTheme.outlineStrong
    readonly property color occupiedTextColor: ShellTheme.onSurface
    readonly property color emptyRingColor: ShellTheme.outline
    readonly property color emptyTextColor: ShellTheme.onSurfaceMuted
    readonly property color mutedTextColor: ShellTheme.onSurfaceMuted
    readonly property color urgentColor: ShellTheme.error

    readonly property real activeCircleSize: vertical ? Math.min(24, width) : 24
    readonly property real inactiveCircleSize: vertical ? Math.min(18, width) : 18
    readonly property real workspaceHitCellWidth: 32
    readonly property real trailingHeight: 28
    readonly property real applicationIconSize: Math.min(18, applicationButtonSize)
    readonly property real applicationButtonSize: vertical ? Math.min(24, width) : 24
    readonly property real rowHorizontalPadding: 2
    readonly property int transitionDuration: ControlMetrics.active ? ControlMetrics.feedbackDuration : 150

    function isAddressIdentity(value) {
        return typeof value === "string" && value.startsWith("name:");
    }

    function workspaceIdentifier(entry) {
        if (!entry || !root.showIdentifiers)
            return "";

        const raw = String(
            entry.numberLabel || entry.workspaceId || ""
        ).trim();
        if (raw.length === 0)
            return "";
        const workspaceId = Number(entry.workspaceId);
        if (root.isAddressIdentity(entry.workspaceId)
                || (Number.isFinite(workspaceId) && workspaceId < 0))
            return raw.charAt(0).toUpperCase();
        if (/^-?\d+$/.test(raw))
            return raw;
        return raw.charAt(0).toUpperCase();
    }

    function workspaceNameLabel(entry) {
        if (!entry || !root.showNames)
            return "";

        const name = String(entry.name || "").trim();
        const numberLabel = String(entry.numberLabel || "").trim();
        if (name.length === 0)
            return "";
        const workspaceId = Number(entry.workspaceId);
        const numberedWorkspace = !root.isAddressIdentity(entry.workspaceId)
            && (Number.isFinite(workspaceId) ? workspaceId >= 0
                : /^-?\d+$/.test(numberLabel));
        if (numberedWorkspace
                && name === numberLabel
                && /^-?\d+$/.test(numberLabel)) {
            return "";
        }
        return name;
    }

    function wheelDirectionForDelta(delta) {
        if (root.scrollMode === "disabled" || Number(delta) === 0)
            return 0;
        const normalDirection = Number(delta) > 0 ? -1 : 1;
        return root.scrollMode === "reversed"
            ? -normalDirection
            : normalDirection;
    }

    function submitWheelDelta(delta, pixelBased) {
        if (!root.interactive
                || root.scrollMode === "disabled"
                || root.wheelCoolingDown
                || Number(delta) === 0) {
            return false;
        }

        const threshold = pixelBased ? 180 : 120;
        root.wheelAccumulator = Math.max(
            -threshold * 2,
            Math.min(threshold * 2, root.wheelAccumulator + Number(delta))
        );
        if (Math.abs(root.wheelAccumulator) < threshold)
            return false;

        const direction = root.wheelDirectionForDelta(
            root.wheelAccumulator
        );
        root.wheelAccumulator = 0;
        if (direction === 0)
            return false;

        root.wheelCoolingDown = true;
        wheelCooldown.restart();
        root.workspaceStepRequested(direction);
        return true;
    }

    function revealActiveWorkspace() {
        Qt.callLater(root.revealActiveWorkspaceNow);
    }

    function revealActiveWorkspaceNow() {
        const indicator = activeIndicator;
        const viewport = vertical ? workspaceFlickable.height : workspaceFlickable.width;
        if (!available || !indicator || viewport <= 0)
            return;

        const start = vertical ? workspaceRow.y + indicator.y : workspaceRow.x + indicator.x;
        const length = vertical ? indicator.height : indicator.width;
        const contentLength = vertical ? workspaceFlickable.contentHeight : workspaceFlickable.contentWidth;
        const offset = vertical ? workspaceFlickable.contentY : workspaceFlickable.contentX;
        const target = length >= viewport ? start : Math.min(start, Math.max(offset, start + length - viewport));
        const bounded = Math.max(0, Math.min(target, contentLength - viewport));
        if (vertical)
            workspaceFlickable.contentY = bounded;
        else
            workspaceFlickable.contentX = bounded;
    }

    objectName: "workspaceSwitcher"
    implicitWidth: vertical ? 36 : available ? workspaceRow.layout.length + rowHorizontalPadding * 2
        : unavailableLabel.implicitWidth + 12
    implicitHeight: vertical && available ? workspaceRow.layout.length + rowHorizontalPadding * 2 : 36
    Accessible.role: Accessible.Grouping
    Accessible.name: outputName.length > 0
        ? qsTr("Workspaces on %1").arg(outputName)
        : qsTr("Workspaces")
    Accessible.ignored: !interactive

    onWorkspacesChanged: root.revealActiveWorkspace()
    onWidthChanged: root.revealActiveWorkspace()
    onHeightChanged: root.revealActiveWorkspace()
    onVerticalChanged: {
        workspaceFlickable.cancelFlick();
        workspaceFlickable.contentX = 0;
        workspaceFlickable.contentY = 0;
        root.revealActiveWorkspace();
    }
    onScrollModeChanged: {
        root.wheelAccumulator = 0;
        root.wheelCoolingDown = false;
        wheelCooldown.stop();
    }

    Component.onCompleted: root.revealActiveWorkspace()

    Timer {
        id: wheelCooldown

        interval: 120
        repeat: false
        onTriggered: root.wheelCoolingDown = false
    }

    Flickable {
        id: workspaceFlickable

        objectName: "workspaceFlickable"
        anchors.fill: parent
        contentWidth: root.vertical ? width : workspaceRow.layout.length + root.rowHorizontalPadding * 2
        contentHeight: root.vertical ? workspaceRow.layout.length + root.rowHorizontalPadding * 2 : height
        clip: true
        interactive: root.interactive && (root.vertical ? contentHeight > height : contentWidth > width)
        boundsBehavior: Flickable.StopAtBounds
        flickableDirection: root.vertical ? Flickable.VerticalFlick : Flickable.HorizontalFlick

        onContentWidthChanged: { if (!root.vertical) root.revealActiveWorkspace(); }
        onContentHeightChanged: { if (root.vertical) root.revealActiveWorkspace(); }

        Item {
            id: workspaceRow

            x: root.vertical ? 0 : root.rowHorizontalPadding
            y: root.vertical ? root.rowHorizontalPadding : 0
            property int layoutRevision: 0

            // Repeater itemAt() is not a property. Re-evaluate the positions
            // when delegates are created or moved as well as when their size changes.
            readonly property var layout: measure(layoutRevision)
            width: root.vertical ? root.width : layout.length
            height: root.vertical ? layout.length : root.height

            function measure(revision: int): var {
                const offsets = [];
                let end = 0;
                for (let i = 0; i < workspaceRepeater.count; ++i) {
                    const item = workspaceRepeater.itemAt(i) as WorkspaceEntry;
                    const length = item?.alongLength ?? 0;
                    if (end > 0 && length > 0)
                        end += 2;
                    offsets.push(end);
                    end += length;
                }
                return { offsets: offsets, length: end };
            }

            Repeater {
                id: workspaceRepeater
                model: root.available ? root.workspaces : []
                onCountChanged: ++workspaceRow.layoutRevision

                delegate: WorkspaceEntry {}

                component WorkspaceEntry: Item {
                    id: workspaceIndicator

                    required property var modelData
                    required property int index

                    readonly property var workspaceData: modelData || ({})
                    readonly property bool validWorkspace:
                        workspaceData.workspaceId !== null
                        && workspaceData.workspaceId !== undefined
                        && (root.isAddressIdentity(workspaceData.workspaceId)
                            || Number.isFinite(Number(workspaceData.workspaceId)))
                    readonly property var workspaceId:
                        root.isAddressIdentity(workspaceData.workspaceId)
                            ? workspaceData.workspaceId
                            : validWorkspace ? Number(workspaceData.workspaceId) : 0
                    readonly property string workspaceName: String(
                        workspaceData.name
                            || workspaceData.numberLabel
                            || workspaceId
                    )
                    readonly property string circleIdentifier:
                        root.workspaceIdentifier(workspaceData)
                    readonly property string nameLabel:
                        root.workspaceNameLabel(workspaceData)
                    readonly property bool workspaceActive: validWorkspace
                        && Boolean(workspaceData.active)
                    readonly property bool workspaceUrgent: validWorkspace
                        && Boolean(workspaceData.urgent)
                    readonly property bool workspaceOccupied: validWorkspace
                        && Boolean(workspaceData.occupied)
                    readonly property var applications: root.showApplications
                        && validWorkspace
                        ? Array.from(workspaceData.applications || [])
                        : []
                    readonly property var visibleApplications:
                        applications.slice(
                            0,
                            root.effectiveMaximumApplications
                        )
                    readonly property int applicationOverflow: Math.max(
                        0,
                        applications.length
                            - root.effectiveMaximumApplications
                    )
                    readonly property bool hasTrailingContent: validWorkspace
                        && (nameLabel.length > 0
                            || visibleApplications.length > 0
                            || applicationOverflow > 0)
                    readonly property real trailingLength: root.vertical
                        ? workspaceTrailingContent.implicitHeight : workspaceTrailingContent.implicitWidth
                    readonly property real targetLength: validWorkspace ? root.workspaceHitCellWidth
                        + (hasTrailingContent ? trailingLength + 6 : 0) : 0

                    function claimActiveIndicator() {
                        if (!workspaceIndicator.validWorkspace)
                            return;
                        root.activeIndicator = workspaceIndicator;
                        root.revealActiveWorkspaceNow();
                        root.revealActiveWorkspace();
                    }

                    objectName: validWorkspace
                        ? "workspaceIndicator-" + workspaceId
                        : ""
                    visible: validWorkspace
                    property real alongLength: targetLength
                    readonly property real offset: workspaceRow.layout.offsets[index] ?? 0
                    x: root.vertical ? 0 : offset
                    y: root.vertical ? offset : 0
                    width: root.vertical ? root.width : alongLength
                    height: root.vertical ? alongLength : root.height
                    z: 1

                    onWorkspaceActiveChanged: {
                        if (workspaceActive) {
                            claimActiveIndicator();
                        } else if (root.activeIndicator
                                === workspaceIndicator) {
                            root.activeIndicator = null;
                        }
                    }
                    onAlongLengthChanged: {
                        if (workspaceActive) {
                            root.revealActiveWorkspaceNow();
                            root.revealActiveWorkspace();
                        }
                    }
                    onOffsetChanged: {
                        if (workspaceActive)
                            root.revealActiveWorkspace();
                    }
                    onIndexChanged: ++workspaceRow.layoutRevision

                    Component.onCompleted: {
                        ++workspaceRow.layoutRevision;
                        if (workspaceActive)
                            claimActiveIndicator();
                    }

                    Component.onDestruction: {
                        if (root.activeIndicator === workspaceIndicator)
                            root.activeIndicator = null;
                    }

                    AbstractButton {
                        font.family: ShellTheme.fontFamily
                        id: workspaceButton

                        objectName: workspaceIndicator.validWorkspace
                            ? "workspaceButton-"
                                + workspaceIndicator.workspaceId
                            : ""
                        anchors.fill: parent
                        enabled: root.interactive
                            && workspaceIndicator.validWorkspace
                        hoverEnabled: true
                        focusPolicy: root.keyboardNavigationEnabled
                            && enabled
                            ? (workspaceIndicator.workspaceActive
                                ? Qt.TabFocus
                                : Qt.StrongFocus)
                            : Qt.NoFocus
                        padding: 0
                        background: Item {}
                        contentItem: Item {}
                        z: 0

                        Accessible.role: Accessible.Button
                        Accessible.name: root.outputName.length > 0
                            ? qsTr("Workspace %1 on %2").arg(
                                workspaceIndicator.workspaceName
                            ).arg(root.outputName)
                            : qsTr("Workspace %1").arg(
                                workspaceIndicator.workspaceName
                            )
                        Accessible.description: {
                            if (workspaceIndicator.workspaceActive
                                    && workspaceIndicator.workspaceUrgent) {
                                return qsTr(
                                    "Current occupied workspace; needs attention"
                                );
                            }
                            if (workspaceIndicator.workspaceActive)
                                return qsTr("Current workspace");
                            if (workspaceIndicator.workspaceUrgent)
                                return qsTr("Workspace needs attention");
                            if (workspaceIndicator.workspaceOccupied)
                                return qsTr("Occupied workspace");
                            return qsTr("Switch to this workspace");
                        }
                        Accessible.selected:
                            workspaceIndicator.workspaceActive
                        Accessible.ignored: !root.interactive
                            || !workspaceIndicator.validWorkspace

                        onClicked: {
                            if (!workspaceIndicator.workspaceActive) {
                                root.workspaceRequested(
                                    workspaceIndicator.workspaceId
                                );
                            }
                        }

                        Keys.onReturnPressed: event => {
                            event.accepted = true;
                            if (root.keyboardNavigationEnabled)
                                workspaceButton.click();
                        }

                        Keys.onEnterPressed: event => {
                            event.accepted = true;
                            if (root.keyboardNavigationEnabled)
                                workspaceButton.click();
                        }
                    }

                    Rectangle {
                        id: workspaceTrailingInteraction

                        x: root.vertical ? (parent.width - width) / 2 : root.workspaceHitCellWidth - 2
                        y: root.vertical ? root.workspaceHitCellWidth - 2 : (parent.height - height) / 2
                        width: root.vertical ? Math.min(parent.width, root.trailingHeight)
                            : Math.max(0, parent.width - root.workspaceHitCellWidth + 2)
                        height: root.vertical ? Math.max(0, parent.height - root.workspaceHitCellWidth + 2)
                            : root.trailingHeight
                        radius: ControlMetrics.radius(Math.min(width, height))
                        visible: workspaceIndicator.hasTrailingContent
                            && (workspaceButton.hovered
                                || workspaceButton.down)
                        color: workspaceButton.down
                            ? ShellTheme.surfacePressed
                            : ShellTheme.surfaceHover
                        z: 1
                        Accessible.ignored: true

                        Behavior on color {
                            enabled: root.animationsEnabled

                            ColorAnimation {
                                duration: ShellTheme.transitionDuration
                                easing.type: Easing.OutCubic
                            }
                        }
                    }

                    Rectangle {
                        id: workspaceCircle

                        objectName: workspaceIndicator.validWorkspace
                            ? "workspaceCircle-"
                                + workspaceIndicator.workspaceId
                            : ""
                        x: ((root.vertical ? parent.width : root.workspaceHitCellWidth) - width) / 2
                        y: ((root.vertical ? root.workspaceHitCellWidth : parent.height) - height) / 2
                        width: workspaceIndicator.workspaceActive
                            ? root.compactSelection && !root.vertical ? root.workspaceHitCellWidth : root.activeCircleSize
                            : root.inactiveCircleSize
                        height: root.compactSelection && workspaceIndicator.workspaceActive
                            ? Math.min(width, 24) : width
                        radius: root.compactSelection ? 7 : ControlMetrics.radius(width)
                        Shape {
                            id: tint
                            visible: root.compactSelection && workspaceIndicator.workspaceActive
                            anchors.fill: parent
                            anchors.margins: workspaceCircle.border.width
                            // 120 degrees clockwise from vertical, projected across the rounded tile.
                            readonly property real span: width * Math.sqrt(3) / 2 + height / 2
                            ShapePath {
                                strokeWidth: -1
                                fillGradient: LinearGradient {
                                    x1: tint.width / 2 - tint.span * Math.sqrt(3) / 4
                                    y1: tint.height / 2 - tint.span / 4
                                    x2: tint.width - x1
                                    y2: tint.height - y1
                                    GradientStop { position: 0; color: ShellTheme.activeStart }
                                    GradientStop { position: 1; color: ShellTheme.activeEnd }
                                }
                                PathRectangle {
                                    width: tint.width
                                    height: tint.height
                                    radius: workspaceCircle.radius - workspaceCircle.border.width
                                }
                            }
                        }
                        Rectangle {
                            visible: root.compactSelection && workspaceIndicator.workspaceOccupied
                                && !workspaceIndicator.workspaceActive
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.top: parent.bottom
                            anchors.topMargin: 2
                            width: 3
                            height: 3
                            radius: 1.5
                            color: ShellTheme.onSurfaceDisabled
                        }
                        color: workspaceIndicator.workspaceActive
                            ? root.activeFillColor
                            : "transparent"
                        border.width: workspaceIndicator.workspaceUrgent
                            ? 2 : root.compactSelection && workspaceIndicator.circleIdentifier ? 0
                            : (workspaceIndicator.workspaceActive
                                ? 1
                                : (workspaceIndicator.workspaceOccupied
                                    ? 1.5
                                    : 1))
                        border.color: workspaceIndicator.workspaceUrgent
                            ? root.urgentColor
                            : (workspaceIndicator.workspaceActive
                                ? root.activeEdgeColor
                                : (workspaceIndicator.workspaceOccupied
                                    ? root.occupiedRingColor
                                    : root.emptyRingColor))
                        scale: workspaceButton.down ? 0.96 : 1
                        z: 2
                        Accessible.ignored: true

                        Behavior on width {
                            enabled: root.animationsEnabled

                            NumberAnimation {
                                duration: root.transitionDuration
                                easing.type: Easing.OutCubic
                            }
                        }

                        Behavior on color {
                            enabled: root.animationsEnabled

                            ColorAnimation {
                                duration: root.transitionDuration
                                easing.type: Easing.OutCubic
                            }
                        }

                        Behavior on border.width {
                            enabled: root.animationsEnabled

                            NumberAnimation {
                                duration: root.transitionDuration
                                easing.type: Easing.OutCubic
                            }
                        }

                        Behavior on border.color {
                            enabled: root.animationsEnabled

                            ColorAnimation {
                                duration: root.transitionDuration
                                easing.type: Easing.OutCubic
                            }
                        }

                        Behavior on scale {
                            enabled: root.animationsEnabled

                            NumberAnimation {
                                duration: 80
                                easing.type: Easing.OutCubic
                            }
                        }

                        Text {
                            font.family: ShellTheme.fontFamily
                            id: workspaceIdentifierText
                            z: 1

                            objectName: workspaceIndicator.validWorkspace
                                ? "workspaceIdentifier-"
                                    + workspaceIndicator.workspaceId
                                : ""
                            anchors.centerIn: parent
                            width: parent.width - 4
                            visible: workspaceIndicator.circleIdentifier
                                .length > 0
                            text: workspaceIndicator.circleIdentifier
                            color: workspaceIndicator.workspaceActive
                                ? (root.compactSelection ? (ShellTheme.standardAccent ? "#11232a" : ShellTheme.primaryForeground)
                                    : root.solidSelection ? ShellTheme.primaryForeground : root.strongTextColor)
                                : (workspaceIndicator.workspaceUrgent
                                    ? root.urgentColor
                                    : (workspaceIndicator.workspaceOccupied
                                        ? root.occupiedTextColor
                                        : root.emptyTextColor))
                            font.pixelSize:
                                root.compactSelection ? 13 : workspaceIndicator.workspaceActive ? 10 : 9
                            font.weight:
                                workspaceIndicator.workspaceActive
                                    ? Font.DemiBold
                                    : Font.Medium
                            horizontalAlignment: Text.AlignHCenter
                            verticalAlignment: Text.AlignVCenter
                            maximumLineCount: 1
                            elide: Text.ElideRight
                            Accessible.ignored: true

                            Behavior on color {
                                enabled: root.animationsEnabled

                                ColorAnimation {
                                    duration: root.transitionDuration
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }

                        Rectangle {
                            anchors.fill: parent
                            anchors.margins: Math.ceil(workspaceCircle.border.width)
                            visible: workspaceButton.hovered
                                || workspaceButton.down
                            radius: Math.max(0, workspaceCircle.radius - anchors.margins)
                            color: Qt.alpha(ShellTheme.onSurface, workspaceButton.down ? 0.14 : 0.07)
                            Accessible.ignored: true

                            Behavior on color {
                                enabled: root.animationsEnabled

                                ColorAnimation {
                                    duration: ShellTheme.transitionDuration
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }

                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            anchors.bottom: parent.bottom
                            width: Math.min(12, parent.width / 2)
                            height: 2
                            radius: 1
                            visible: ControlMetrics.active && ControlMetrics.structured && workspaceIndicator.workspaceActive
                            color: root.activeEdgeColor
                        }

                        Rectangle {
                            objectName: workspaceIndicator.validWorkspace
                                ? "workspaceUrgentMarker-"
                                    + workspaceIndicator.workspaceId
                                : ""
                            visible: workspaceIndicator.workspaceUrgent
                            anchors {
                                right: parent.right
                                rightMargin: -1
                                top: parent.top
                                topMargin: -1
                            }
                            width: 5
                            height: 5
                            radius: width / 2
                            color: root.urgentColor
                            border.width: 1
                            border.color: ShellTheme.card
                            Accessible.ignored: true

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
                        }
                    }

                    Grid {
                        id: workspaceTrailingContent

                        x: root.vertical ? (parent.width - width) / 2 : root.workspaceHitCellWidth + 2
                        y: root.vertical ? root.workspaceHitCellWidth + 2 : (parent.height - height) / 2
                        columns: root.vertical ? 1 : workspaceIndicator.visibleApplications.length + 2
                        horizontalItemAlignment: root.vertical ? Grid.AlignHCenter : Grid.AlignLeft
                        spacing: 5
                        visible: workspaceIndicator.hasTrailingContent
                        z: 3

                        Text {
                            font.family: ShellTheme.fontFamily
                            objectName: workspaceIndicator.validWorkspace
                                ? "workspaceLabel-"
                                    + workspaceIndicator.workspaceId
                                : ""
                            visible: workspaceIndicator.nameLabel.length > 0
                            width: Math.min(implicitWidth, root.vertical ? Math.max(0, root.width - 4) : 88)
                            text: workspaceIndicator.nameLabel
                            color: workspaceIndicator.workspaceActive
                                ? root.strongTextColor
                                : (workspaceIndicator.workspaceUrgent
                                    ? root.urgentColor
                                    : (workspaceIndicator.workspaceOccupied
                                        ? root.occupiedTextColor
                                        : root.emptyTextColor))
                            font.pixelSize: 11
                            font.weight: workspaceIndicator.workspaceActive
                                ? Font.DemiBold
                                : Font.Medium
                            maximumLineCount: 1
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                            Accessible.ignored: true

                            Behavior on color {
                                enabled: root.animationsEnabled

                                ColorAnimation {
                                    duration: root.transitionDuration
                                    easing.type: Easing.OutCubic
                                }
                            }
                        }

                        Repeater {
                            model: workspaceIndicator.visibleApplications

                            delegate: AbstractButton {
                                font.family: ShellTheme.fontFamily
                                id: applicationButton

                                required property var modelData
                                required property int index

                                readonly property string activationKey: String(
                                    modelData.activationKey || ""
                                )
                                readonly property bool applicationActive:
                                    Boolean(modelData.active)
                                readonly property int applicationCount:
                                    Math.max(1, Number(modelData.count || 1))

                                objectName: "workspaceApplication-"
                                    + workspaceIndicator.workspaceId
                                    + "-" + index
                                width: root.applicationButtonSize
                                height: root.applicationButtonSize
                                enabled: root.interactive
                                    && workspaceIndicator.workspaceActive
                                    && Boolean(modelData.activatable)
                                hoverEnabled: enabled
                                focusPolicy: root.keyboardNavigationEnabled
                                    && enabled
                                    ? Qt.StrongFocus
                                    : Qt.NoFocus
                                padding: 0

                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Activate %1").arg(
                                    String(modelData.label || "application")
                                )
                                Accessible.description:
                                    applicationActive
                                        ? qsTr("Active window")
                                        : qsTr("Window on the current workspace")
                                Accessible.selected: applicationActive
                                Accessible.ignored: !enabled

                                onClicked: {
                                    root.applicationRequested(
                                        workspaceIndicator.workspaceId,
                                        applicationButton.activationKey
                                    );
                                }

                                background: Rectangle {
                                    radius: ControlMetrics.radius(height)
                                    color: applicationButton.down
                                        ? ShellTheme.surfacePressed
                                        : (applicationButton.hovered
                                            ? ShellTheme.surfaceHover
                                            : "transparent")
                                    border.width: applicationButton.activeFocus
                                        || (ControlMetrics.precise && applicationButton.hovered) ? 1 : 0
                                    border.color: root.activeEdgeColor

                                    Behavior on color {
                                        enabled: root.animationsEnabled

                                        ColorAnimation {
                                            duration:
                                                ShellTheme.transitionDuration
                                            easing.type: Easing.OutCubic
                                        }
                                    }

                                    Behavior on border.color {
                                        enabled: root.animationsEnabled

                                        ColorAnimation {
                                            duration:
                                                ShellTheme.transitionDuration
                                            easing.type: Easing.OutCubic
                                        }
                                    }
                                }

                                contentItem: Item {
                                    Image {
                                        id: applicationIcon

                                        objectName: "workspaceApplicationIcon-"
                                            + workspaceIndicator.workspaceId
                                            + "-" + applicationButton.index
                                        anchors.centerIn: parent
                                        width: root.applicationIconSize
                                        height: root.applicationIconSize
                                        source: String(
                                            applicationButton.modelData
                                                .iconSource || ""
                                        )
                                        visible: source.toString().length > 0
                                            && status === Image.Ready
                                        asynchronous: true
                                        fillMode: Image.PreserveAspectFit
                                        opacity:
                                            applicationButton.applicationActive
                                                ? 1
                                                : (workspaceIndicator
                                                        .workspaceActive
                                                    ? 0.82
                                                    : 0.65)
                                        Accessible.ignored: true
                                    }

                                    Text {
                                        font.family: ShellTheme.fontFamily
                                        objectName:
                                            "workspaceApplicationFallback-"
                                            + workspaceIndicator.workspaceId
                                            + "-" + applicationButton.index
                                        anchors.centerIn: parent
                                        visible: !applicationIcon.visible
                                        text: String(
                                            applicationButton.modelData
                                                .fallbackInitial || "?"
                                        ).charAt(0).toUpperCase()
                                        color:
                                            workspaceIndicator.workspaceActive
                                                ? root.strongTextColor
                                                : root.mutedTextColor
                                        opacity:
                                            applicationButton.applicationActive
                                                ? 1
                                                : (workspaceIndicator
                                                        .workspaceActive
                                                    ? 0.82
                                                    : 0.65)
                                        font.pixelSize: Math.max(
                                            8,
                                            root.applicationIconSize - 7
                                        )
                                        font.weight: Font.Bold
                                        Accessible.ignored: true
                                    }

                                    Rectangle {
                                        objectName:
                                            "workspaceApplicationActiveMarker-"
                                            + workspaceIndicator.workspaceId
                                            + "-" + applicationButton.index
                                        visible:
                                            applicationButton.applicationActive
                                        anchors {
                                            horizontalCenter:
                                                parent.horizontalCenter
                                            bottom: parent.bottom
                                        }
                                        width: 7
                                        height: 2
                                        radius: 1
                                        color: ShellTheme.primary
                                        Accessible.ignored: true

                                        Behavior on color {
                                            enabled: root.animationsEnabled

                                            ColorAnimation {
                                                duration:
                                                    ShellTheme.transitionDuration
                                                easing.type: Easing.OutCubic
                                            }
                                        }
                                    }

                                    Rectangle {
                                        objectName:
                                            "workspaceApplicationCount-"
                                            + workspaceIndicator.workspaceId
                                            + "-" + applicationButton.index
                                        visible:
                                            applicationButton.applicationCount
                                                > 1
                                        anchors {
                                            right: parent.right
                                            rightMargin: -2
                                            bottom: parent.bottom
                                            bottomMargin: -2
                                        }
                                        width: 10
                                        height: 10
                                        radius: width / 2
                                        color: ShellTheme.primaryContainer
                                        border.color: ShellTheme.primary
                                        border.width: 1

                                        Behavior on color {
                                            enabled: root.animationsEnabled

                                            ColorAnimation {
                                                duration:
                                                    ShellTheme.transitionDuration
                                                easing.type: Easing.OutCubic
                                            }
                                        }

                                        Behavior on border.color {
                                            enabled: root.animationsEnabled

                                            ColorAnimation {
                                                duration:
                                                    ShellTheme.transitionDuration
                                                easing.type: Easing.OutCubic
                                            }
                                        }

                                        Text {
                                            font.family: ShellTheme.fontFamily
                                            anchors.centerIn: parent
                                            text: applicationButton
                                                .applicationCount
                                            color: root.strongTextColor
                                            font.pixelSize: 7
                                            font.weight: Font.Bold
                                            Accessible.ignored: true
                                        }

                                        Accessible.ignored: true
                                    }
                                }
                            }
                        }

                        Item {
                            objectName: "workspaceApplicationOverflow-"
                                + workspaceIndicator.workspaceId
                            visible: workspaceIndicator.applicationOverflow > 0
                            width: overflowLabel.implicitWidth + 2
                            height: root.applicationButtonSize
                            Accessible.role: Accessible.StaticText
                            Accessible.name: qsTr("%1 more applications").arg(
                                workspaceIndicator.applicationOverflow
                            )
                            Accessible.ignored: !visible

                            Text {
                                font.family: ShellTheme.fontFamily
                                id: overflowLabel

                                anchors.centerIn: parent
                                text: "+"
                                    + workspaceIndicator.applicationOverflow
                                color: workspaceIndicator.workspaceActive
                                    ? root.strongTextColor
                                    : root.mutedTextColor
                                opacity: 0.78
                                font.pixelSize: 9
                                font.weight: Font.DemiBold
                                Accessible.ignored: true
                            }
                        }
                    }

                    Rectangle {
                        objectName: workspaceIndicator.validWorkspace
                            ? "workspaceFocusRing-"
                                + workspaceIndicator.workspaceId
                            : ""
                        x: ((root.vertical ? parent.width : root.workspaceHitCellWidth) - width) / 2
                        y: ((root.vertical ? root.workspaceHitCellWidth : parent.height) - height) / 2
                        visible: workspaceButton.activeFocus
                        width: workspaceCircle.width + 4
                        height: width
                        radius: workspaceCircle.radius + 2
                        color: "transparent"
                        border.width: ControlMetrics.active ? ControlMetrics.focusWidth : 1
                        border.color: ControlMetrics.focusColor
                        z: 5
                        Accessible.ignored: true

                        Behavior on border.color {
                            enabled: root.animationsEnabled

                            ColorAnimation {
                                duration: ShellTheme.transitionDuration
                                easing.type: Easing.OutCubic
                            }
                        }
                    }

                    Behavior on alongLength {
                        enabled: root.animationsEnabled
                        NumberAnimation { duration: root.transitionDuration; easing.type: Easing.OutCubic }
                    }
                }
            }
        }
    }

    MouseArea {
        objectName: "workspaceWheelArea"
        anchors.fill: parent
        z: 10
        enabled: root.interactive && root.available
        acceptedButtons: Qt.NoButton

        onWheel: wheel => {
            const pixelVertical = Math.abs(wheel.pixelDelta.y);
            const pixelHorizontal = Math.abs(wheel.pixelDelta.x);
            const angleVertical = Math.abs(wheel.angleDelta.y);
            const angleHorizontal = Math.abs(wheel.angleDelta.x);
            if (pixelHorizontal > pixelVertical
                    || (pixelVertical === 0
                        && angleHorizontal > angleVertical)) {
                wheel.accepted = false;
                return;
            }

            if (root.scrollMode === "disabled") {
                wheel.accepted = false;
                return;
            }

            const pixelBased = pixelVertical > 0;
            const delta = pixelBased
                ? wheel.pixelDelta.y
                : wheel.angleDelta.y;
            root.submitWheelDelta(delta, pixelBased);
            wheel.accepted = true;
        }
    }

    Text {
        font.family: ShellTheme.fontFamily
        id: unavailableLabel

        objectName: "workspaceUnavailableLabel"
        anchors.centerIn: parent
        visible: !root.available
        text: root.vertical ? "—" : qsTr("Workspaces unavailable")
        color: root.mutedTextColor
        font.pixelSize: 11
        Accessible.role: Accessible.StaticText
        Accessible.name: root.outputName.length > 0
            ? qsTr("Workspaces unavailable on %1").arg(root.outputName)
            : qsTr("Workspaces unavailable")
        Accessible.ignored: !root.interactive

        Behavior on color {
            enabled: root.animationsEnabled

            ColorAnimation {
                duration: ShellTheme.transitionDuration
                easing.type: Easing.OutCubic
            }
        }
    }
}
