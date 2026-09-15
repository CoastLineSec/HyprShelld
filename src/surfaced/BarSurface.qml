pragma ComponentBehavior: Bound

import QtQuick
import Quickshell
import Quickshell.Wayland
import HyprShelld.Client
import HyprShelld.UI
import "components" as Components

// PanelWindow and margins are supplied by Quickshell's runtime backend.
PanelWindow { // qmllint disable uncreatable-type
    id: root

    signal launcherRequested(string outputName)
    signal timeSettingsRequested()

    property var modelData
    required property bool shellDegraded
    required property string healthSummary
    required property bool failureNoticeActive
    required property string failureNoticeScreenName
    required property string failureNoticeText
    required property var workspaceSource
    property int shellInnerSpacing: 8
    property int shellOuterSpacing: 12
    readonly property int configuredInnerSpacing: Math.max(
        0, Math.min(32, shellInnerSpacing)
    )
    readonly property int configuredOuterSpacing: Math.max(
        0, Math.min(32, shellOuterSpacing)
    )
    readonly property string outputName: root.modelData
        ? root.modelData.name
        : ""
    readonly property int visibleWorkspaceCoveringMode: {
        if (!root.workspaceSource || !root.workspaceSource.available)
            return 0;
        root.workspaceSource.snapshot;
        return root.workspaceSource.coveringModeForOutput(root.outputName);
    }
    readonly property bool attachedToTopEdge:
        root.visibleWorkspaceCoveringMode === 1
    readonly property int outerMargin: root.attachedToTopEdge
        ? 0 : root.configuredOuterSpacing
    readonly property int sideMargin: root.outerMargin
    readonly property int inwardSpacing: root.attachedToTopEdge
        ? 0 : root.configuredInnerSpacing
    readonly property var startComponentInstances: {
        ComponentRuntimeClient.planRevision;
        ComponentRuntimeClient.planDigest;
        ComponentRuntimeClient.planCurrent;
        ComponentRuntimeClient.usingFallback;
        return ComponentRuntimeClient.barInstances(
            "main",
            root.outputName,
            "start"
        );
    }
    readonly property var centerComponentInstances: {
        ComponentRuntimeClient.planRevision;
        ComponentRuntimeClient.planDigest;
        ComponentRuntimeClient.planCurrent;
        ComponentRuntimeClient.usingFallback;
        return ComponentRuntimeClient.barInstances(
            "main",
            root.outputName,
            "center"
        );
    }
    readonly property var endComponentInstances: {
        ComponentRuntimeClient.planRevision;
        ComponentRuntimeClient.planDigest;
        ComponentRuntimeClient.planCurrent;
        ComponentRuntimeClient.usingFallback;
        return ComponentRuntimeClient.barInstances(
            "main",
            root.outputName,
            "end"
        );
    }

    screen: modelData
    color: "transparent"
    aboveWindows: true
    implicitHeight: bar.implicitHeight
    exclusionMode: ExclusionMode.Auto

    anchors {
        top: true
        left: true
        right: true
    }

    // qmllint disable unqualified
    // qmllint disable unresolved-type
    margins {
        top: root.outerMargin
        bottom: root.inwardSpacing
        left: root.sideMargin
        right: root.sideMargin
    }
    // qmllint enable unresolved-type
    // qmllint enable unqualified

    surfaceFormat.opaque: false

    WlrLayershell.layer: WlrLayer.Top
    WlrLayershell.namespace: "hyprshelld:bar"
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    mask: Region {
        item: bar
        topLeftRadius: bar.renderedOuterTopLeftCornerRadius
        topRightRadius: bar.renderedOuterTopRightCornerRadius
        bottomLeftRadius: bar.renderedOuterBottomLeftCornerRadius
        bottomRightRadius: bar.renderedOuterBottomRightCornerRadius
    }

    Bar {
        id: bar

        anchors.fill: parent
        barHeight: ConfigClient.barHeight
        shellBorderEnabled: ConfigClient.shellBorderEnabled
        shellBorderWidth: ConfigClient.shellBorderWidth
        shellBorderRadius: ConfigClient.shellBorderRadius
        screenName: root.modelData ? root.modelData.name : ""
        configurationAvailable: ConfigClient.available
        startComponent: Component {
            Components.BarComponentHost {
                instances: root.startComponentInstances
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                interactive: true
                keyboardNavigationEnabled: false
                height: bar.barHeight

                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
            }
        }
        centerComponent: Component {
            Components.BarComponentHost {
                instances: root.centerComponentInstances
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                interactive: true
                keyboardNavigationEnabled: false
                height: bar.barHeight

                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
            }
        }
        endComponent: Component {
            Components.BarComponentHost {
                instances: root.endComponentInstances
                outputName: root.outputName
                workspaceSource: root.workspaceSource
                interactive: true
                keyboardNavigationEnabled: false
                height: bar.barHeight

                onLauncherRequested: outputName => {
                    root.launcherRequested(outputName);
                }
                onTimeSettingsRequested: root.timeSettingsRequested()
            }
        }
        shellDegraded: root.shellDegraded
        healthSummary: root.healthSummary
        failureNoticeVisible: root.failureNoticeActive
            && root.modelData
            && root.modelData.name === root.failureNoticeScreenName
        failureNoticeText: root.failureNoticeText
    }

    LoginStartupReporter {
        surface: bar
        outputName: root.outputName
    }

    Binding {
        target: bar
        property: "attachedToTopEdge"
        value: root.attachedToTopEdge
    }
}
