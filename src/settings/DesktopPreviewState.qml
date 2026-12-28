pragma ComponentBehavior: Bound

import QtQuick
import HyprShelld.UI

// A read-only view of the editors. Draft lifetime and conflict resolution stay
// with each editor. In particular, never install a draft font, icon theme or palette.
QtObject {
    id: root
    required property var bar
    required property var wallpaper
    required property string connector
    required property real displayWidth
    required property real displayHeight
    property var appearance: null
    property var colors: null
    property var layout: null
    property var windows: null
    readonly property string windowLayout: windows?.projectionInitialized
        ? windows.draftValue(windows.layoutId) || "dwindle" : "dwindle"
    property var preferences: null
    readonly property var typography: appearance?.typographyCard ?? null
    readonly property bool editingColors: !!colors?.draftDirty && !colors.draftIssue
    readonly property bool localPalette: !!colors?.initialized && !colors?.runtime?.available
        && colors.draft.source !== "wallpaper" && !colors.draftIssue
    readonly property bool pending: editingColors || !!wallpaper?.draft
        || !!typography?.dirty || !!appearance?.draftDirty || !!windows?.draftDirty

    function colorFor(mode: string, role: string): color {
        const variant = ShellTheme.normalizedMode(mode);
        const resolved = localPalette || (editingColors && (colors.draft?.source !== "wallpaper"
            || colors.resolution?.sourceReady));
        const draft = resolved ? colors.previewPalettes[variant]?.[role] : undefined;
        return draft === undefined ? ShellTheme.colorFor(variant, role) : Qt.color(draft);
    }

    readonly property color primary: colorFor(ShellTheme.effectiveMode, "primary")
    readonly property color companion: colorFor(ShellTheme.effectiveMode, "companion")
    readonly property string fontFamily: typography?.dirty
        ? ShellTheme.identity.previewFont(typography.draftFont) : ShellTheme.fontFamily
    readonly property string iconTheme: typography?.dirty
        ? ShellTheme.identity.previewTheme(typography.draftIcons) : ShellTheme.iconTheme

    function themedIcon(name: string, fallback: string): string {
        if (!name || (iconTheme === ShellTheme.iconTheme && fallback))
            return fallback;
        return ShellTheme.identity.previewIcon(iconTheme, name).toString() || fallback;
    }

    readonly property bool joined: !!bar && FrameGeometry.appliesToOutput(
        bar.connectedFrameEnabled, bar.connectedFrameOutput, connector)
    readonly property bool showBar: !!bar && (joined || !bar.standaloneBarOutput || bar.standaloneBarOutput === connector)
    readonly property bool showDock: !!bar?.dockEnabled && (joined || !bar.standaloneDockOutput || bar.standaloneDockOutput === connector)
    readonly property string barEdge: joined ? bar.connectedFrameBarEdge : bar?.standaloneBarEdge ?? "top"
    readonly property string dockEdge: joined ? bar.connectedFrameDockEdge : bar?.standaloneDockEdge ?? "bottom"
    readonly property int dockSize: preferences?.editingDockSize ?? layout?.editingDockSize ?? bar?.dockIconSize ?? FrameGeometry.dockIconSize
    readonly property int dockSpacing: layout?.editingDockSpacing ?? bar?.dockItemSpacing ?? FrameGeometry.defaultDock.itemSpacing
    readonly property int railThickness: layout?.editingRail ?? bar?.railThickness ?? FrameGeometry.railThickness
    readonly property int innerRadius: layout?.editingRadius ?? bar?.innerRadius ?? FrameGeometry.innerRadius

    function value(id, fallback) {
        return appearance?.projectionInitialized && id ? appearance.draftValue(id) ?? fallback : fallback;
    }

    function gap(id, fallback) {
        const values = value(id, null);
        return [0, 1, 2, 3].map(i => Number(values?.[i] ?? fallback) || 0);
    }

    readonly property int borderWidth: Math.max(0, value(appearance?.borderSizeId,
        bar?.borderDraftEnabled ? bar.borderDraftWidth : 0))
    readonly property int radius: Math.max(0, value(appearance?.roundingId, bar?.borderDraftRadius ?? 0))
    readonly property var gapsIn: preferences?.editingGap !== undefined
        ? Array(4).fill(preferences.editingGap) : gap(appearance?.gapsInId, bar?.spacingDraftInner ?? 0)
    readonly property var gapsOut: gap(appearance?.gapsOutId, bar?.spacingDraftOuter ?? 0)
    readonly property bool shadow: value(appearance?.shadowId, false)
    readonly property int shadowRange: Math.max(0, value(appearance?.shadowRangeId, 0))
    readonly property bool blur: value(appearance?.blurId, false)
    readonly property real opacityActive: value(appearance?.activeOpacityId, 1)
    readonly property real opacityInactive: value(appearance?.inactiveOpacityId, 1)
}
