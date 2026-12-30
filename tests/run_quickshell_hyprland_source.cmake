foreach(required_variable
        QUICKSHELL_EXECUTABLE
        QML_IMPORT_PATH
        BARD_SOURCE_DIR
        TEST_BUILD_ROOT
        TEST_ROOT
        TEST_QML)
    if(NOT DEFINED ${required_variable}
            OR "${${required_variable}}" STREQUAL "")
        message(FATAL_ERROR "Missing ${required_variable}")
    endif()
endforeach()

# Offscreen Quickshell has no layer-shell backend. The notification center
# tests execute NotificationPlacement and the real button geometry. Check
# the remaining native bindings here so that disconnecting them also fails.
# Consume strings intact, including escaped quotes and URL slashes, before
# discarding comments. Keep both the input and each expected block scalar.
function(require_layer_binding file)
    file(READ "${BARD_SOURCE_DIR}/${file}" source)
    set(quoted [=["([^"\\]|\\.)*"|'([^'\\]|\\.)*'|`([^`\\]|\\.)*`]=])
    set(block_comment [=[/\*([^*]|\*+[^*/])*\*+/]=])
    set(content "")
    while(1)
        string(REGEX MATCH "${quoted}|//[^\r\n]*|${block_comment}" token "${source}")
        if(token STREQUAL "")
            string(APPEND content "${source}")
            break()
        endif()
        string(FIND "${source}" "${token}" offset)
        string(SUBSTRING "${source}" 0 ${offset} prefix)
        string(APPEND content "${prefix}")
        if(NOT token MATCHES "^/")
            string(APPEND content "${token}")
        endif()
        string(LENGTH "${token}" length)
        math(EXPR next "${offset} + ${length}")
        string(SUBSTRING "${source}" ${next} -1 source)
    endwhile()
    string(REGEX REPLACE "[ \t\r\n]+" "" content "${content}")

    # ARGN as a list would split statements at semicolons or combine
    # adjacent arguments around an unmatched array subscript.
    math(EXPR last "${ARGC} - 1")
    foreach(index RANGE 1 ${last})
        string(REGEX REPLACE "[ \t\r\n]+" "" binding "${ARGV${index}}")
        string(FIND "${content}" "${binding}" found)
        if(found LESS 0)
            message(FATAL_ERROR "Missing notification surface binding in ${file}: ${ARGV${index}}")
        endif()
    endforeach()
endfunction()

require_layer_binding(shell.qml
[=[
Binding {
    target: NotificationBannerClient
    property: "enabled"
    value: presentation.enabled
}
]=]
[=[
readonly property var bannerScreen: Quickshell.screens.find(s => s.name === bannerOutput) ?? null
readonly property BarOutput bannerHost: bars.instances.find(
    output => (output as BarOutput)?.sourceBar.outputName === bannerOutput) as BarOutput
readonly property BarSurface bannerBar: bannerHost?.sourceBar ?? null
readonly property bool bannerPermitted: presentation.permitted

NotificationPlacement {
    id: presentation
    enabled: root.desktopVisible && ConfigClient.available
    outputAvailable: !!root.bannerScreen && root.bannerFramed === root.frameScreens.includes(root.bannerScreen)
    fullscreen: hyprlandWorkspaceSource.coveringModeForOutput(root.bannerOutput) === 2
    framed: root.bannerFramed
    centerOpen: root.popoutOpen && root.popoutSource?.outputName === root.bannerOutput
        && root.popoutKind === BarWidgetPopout.Notifications
    notification: root.bannerNotice
    panelRequested: root.popoutOpen
    panel: root.bannerHost?.panelBounds ?? Qt.rect(0, 0, 0, 0)
    firewall: root.bannerOutput === firewallPrompt.outputName
        ? Qt.rect(corner.work.right - gap - firewallPrompt.occupiedWidth, corner.work.y + gap,
                  firewallPrompt.occupiedWidth, firewallPrompt.occupiedHeight)
        : Qt.rect(0, 0, 0, 0)
    area: corner.area
    cardSize: corner.cardSize
    cardVisible: corner.visible
    onWorkAreaRequested: Hyprland.refreshMonitors()
}
readonly property var frameNotice: bannerFramed && bannerPermitted ? bannerNotice : null

function withdrawBanner() {
    bannerNotice = null;
    NotificationBannerClient.withdrawBanner();
}

function updateBanner() {
    const id = NotificationBannerClient.notificationId;
    if (!desktopVisible || !id) {
        bannerNotice = null;
        return;
    }
    const fresh = id !== bannerNotice?.id;
    if (fresh) {
        bannerNotice = null;
        const focused = Hyprland.focusedMonitor?.name ?? "";
        const output = Quickshell.screens.find(s => s.name === focused) ?? Quickshell.screens[0];
        bannerOutput = output?.name ?? "";
        bannerFramed = frameScreens.includes(output);
    }
    if (!bannerPermitted) {
        withdrawBanner();
        return;
    }
    const side = !fresh ? bannerNotice.side : !bannerFramed ? corner.cornerFor(bannerBar)
        : popoutSource?.outputName === bannerOutput && popoutPlacement === "left" ? "left" : "right";
    bannerNotice = { id, output: bannerOutput, side,
        appName: NotificationBannerClient.appName, summary: NotificationBannerClient.summary,
        body: NotificationBannerClient.body, critical: NotificationBannerClient.critical,
        version: NotificationBannerClient.bannerVersion || NotificationBannerClient.actionToken,
        token: NotificationBannerClient.actionToken, actions: NotificationBannerClient.actionLabels };
}

onBannerPermittedChanged: { if (!bannerPermitted && bannerNotice) withdrawBanner(); }

Connections {
    target: NotificationBannerClient
    function onChanged() { root.updateBanner(); }
}

NotificationCorner {
    id: corner
    output: root.bannerScreen ?? Quickshell.screens[0] ?? null
    permitted: !root.bannerFramed && root.bannerPermitted
    placement: presentation
    bar: root.bannerBar
}
]=]
[=[
readonly property BarSurface sourceBar: barSurface
readonly property rect panelBounds: (standalonePanel.item as BarPopoutSurface)?.occupiedBounds
    ?? Qt.rect(0, 0, 0, 0)

BarSurface {
    id: barSurface
]=]
[=[
BarPopoutSurface {
    sourceBar: barSurface
    layers: root.panelLayers
    dockItemCount: root.dockApps?.items.length ?? 1
    yieldToCard: barSurface.outputName === root.bannerOutput && presentation.shieldPanel
    requestedOpen: barSurface.popoutOpen
    onDismissRequested: barSurface.popoutDismissRequested()
    onClosedCompletely: barSurface.popoutClosedCompletely()
}
]=])

require_layer_binding(NotificationCorner.qml
[=[
PanelWindow {
    id: root

    required property NotificationPlacement placement
    readonly property var notice: placement.cornerNotice
    required property bool permitted
    required property BarSurface bar
    readonly property int gap: placement.gap
    readonly property bool left: placement.left
    readonly property var reserved: output ? Hyprland.monitorFor(output)?.lastIpcObject?.reserved : null
    function inset(edge: string, index: int): int {
        if (bar?.edge === edge)
            return bar.visible && !bar.dynamicVisibility ? bar.outerMargin + bar.thickness + bar.inwardSpacing : 0;
        return reserved?.[index] ?? 0;
    }
    readonly property rect work: Qt.rect(inset("left", 0), inset("top", 1),
        Math.max(0, (output?.width ?? 0) - inset("left", 0) - inset("right", 2)),
        Math.max(0, (output?.height ?? 0) - inset("top", 1) - inset("bottom", 3)))
    function overlay(edge: string): int {
        return bar?.dynamicVisibility && bar.visible && bar.edge === edge ? bar.thickness + bar.outerMargin : 0;
    }
    readonly property int topInset: overlay("top")
    readonly property rect area: Qt.rect(work.x + gap + overlay("left"), work.y + gap + topInset,
        Math.max(1, work.width - 2 * gap - overlay("left") - overlay("right")),
        Math.max(1, work.height - 2 * gap - topInset - overlay("bottom")))
    readonly property size cardSize: Qt.size(Math.min(card.implicitWidth, area.width), card.implicitHeight)

    function cornerFor(source: BarSurface): string {
        const regions = source?.componentRegions;
        return card.corner(source?.edge ?? "", regions?.start ?? [], regions?.center ?? [], regions?.end ?? []);
    }

    visible: permitted && (!!notice || card.progress > 0)
    color: "transparent"
    anchors { top: true; left: root.left; right: !root.left }
    property margins offsets
    offsets.top: Math.round(placement.position.y - work.y)
    offsets.left: Math.round(placement.position.x - work.x)
    offsets.right: Math.round(work.right - placement.position.x - cardSize.width)
    margins: offsets
    required property var output
    screen: output
    implicitWidth: cardSize.width
    implicitHeight: placement.surfaceHeight
    surfaceFormat.opaque: false
    exclusionMode: ExclusionMode.Normal
    exclusiveZone: 0
    WlrLayershell.namespace: "hyprshelld:notification"
    WlrLayershell.layer: WlrLayer.Overlay
    WlrLayershell.keyboardFocus: WlrKeyboardFocus.None

    component ButtonRegion: Region {
        required property rect bounds
        x: Math.round(bounds.x)
        y: Math.round(bounds.y)
        width: bounds.width
        height: bounds.height
    }
    mask: Region {
        ButtonRegion {
            bounds: root.placement.blockBody ? Qt.rect(0, 0, card.width, card.height) : Qt.rect(0, 0, 0, 0)
        }
        ButtonRegion {
            readonly property Item closeButton: card.dismissButton
            bounds: card.enabled && closeButton.visible
                ? Qt.rect(closeButton.parent.x, closeButton.parent.y, closeButton.width, closeButton.height)
                : Qt.rect(0, 0, 0, 0)
        }
        ButtonRegion { bounds: card.actionRect(0) }
        ButtonRegion { bounds: card.actionRect(1) }
        ButtonRegion { bounds: card.actionRect(2) }
    }

    NotificationCard {
        id: card
        width: parent.width
        height: implicitHeight
        notice: root.permitted ? root.notice : null
        reducedMotion: !root.permitted || !ControlMetrics.motionEnabled
        fromLeft: root.left
        onActionRequested: (token, index) => NotificationBannerClient.invokeAction(token, index)
        onDismissRequested: token => NotificationBannerClient.dismissBanner(token)
    }
}
]=])

require_layer_binding(BarPopoutSurface.qml
[=[
readonly property rect occupiedBounds: FrameGeometry.screenRect(sourceBar.edge,
    popout.detachedRect, width, height)
readonly property string dockEdge: ConfigClient.standaloneDockEdge
]=]
[=[
WlrLayershell.layer: root.yieldToCard ? WlrLayer.Top : WlrLayer.Overlay
WlrLayershell.namespace: "hyprshelld:bar-popout"
]=])

require_layer_binding(../qml/HyprShelld/UI/BarWidgetPopout.qml
[=[
readonly property rect detachedRect: Qt.rect(motion.fitX(motion.area, motion.fullWidth),
    motion.area.y + motion.gap, motion.fullWidth, motion.fullHeight)
readonly property int shoulderRadius: connectedFrame
    ? Math.min(motion.maxShoulder, Math.floor(panel.height / 2)) : 0
]=])

require_layer_binding(IncomingFirewallPrompt.qml
[=[
readonly property int occupiedWidth: prompt.item?.visible ? prompt.item.width : 0
readonly property int occupiedHeight: prompt.item?.visible ? prompt.item.height : 0
readonly property string outputName: prompt.item?.screen?.name ?? ""
]=])

require_layer_binding(NotificationPlacement.qml
[=[
signal workAreaRequested()
readonly property double cornerId: cornerNotice?.id ?? 0
onCornerIdChanged: { if (cornerId) workAreaRequested(); }

property var lastGeometry: null
readonly property bool left: cornerNotice ? cornerNotice.side === "left" : cardVisible && !!lastGeometry?.left
onCardVisibleChanged: { if (!cardVisible) lastGeometry = null; }
]=]
[=[
onPositionChanged: remember()
onCornerNoticeChanged: remember()
onPanelOpenChanged: {
    if (panelOpen && cornerNotice) {
        remember();
        workAreaRequested();
    }
}
]=])

get_filename_component(test_root_name "${TEST_ROOT}" NAME)
get_filename_component(test_root_parent "${TEST_ROOT}" DIRECTORY)
if(NOT test_root_name STREQUAL ".hws"
        OR NOT test_root_parent STREQUAL TEST_BUILD_ROOT)
    message(FATAL_ERROR "Refusing unsafe test root: ${TEST_ROOT}")
endif()

file(REMOVE_RECURSE "${TEST_ROOT}")
foreach(directory config state cache data)
    file(MAKE_DIRECTORY "${TEST_ROOT}/${directory}")
endforeach()

# AF_UNIX paths are limited to roughly 108 bytes on Linux. The source tree can
# live below a much longer checkout path, so keep only the socket-bearing XDG
# runtime directory under a short, per-run temporary path.
set(runtime_parent "$ENV{TMPDIR}")
if(runtime_parent STREQUAL "")
    set(runtime_parent "/tmp")
endif()
string(RANDOM LENGTH 10 ALPHABET 0123456789abcdef runtime_suffix)
set(short_runtime "${runtime_parent}/hyprshelld-hws-${runtime_suffix}")
file(MAKE_DIRECTORY "${short_runtime}")
file(
    CHMOD
    "${short_runtime}"
    PERMISSIONS
        OWNER_READ
        OWNER_WRITE
        OWNER_EXECUTE
)

set(test_config "${TEST_ROOT}/fixture")
file(MAKE_DIRECTORY "${test_config}/bard")
configure_file("${TEST_QML}" "${test_config}/shell.qml" COPYONLY)
foreach(source_file
        KeyboardLayoutSource.qml
        KeyboardLayoutProtocol.js
        HyprlandWorkspaceSource.qml
        HyprlandSocketRequest.qml
        HyprlandEventStream.qml
        WorkspaceProjection.js
        HyprlandWorkspaceProtocol.js)
    configure_file(
        "${BARD_SOURCE_DIR}/${source_file}"
        "${test_config}/bard/${source_file}"
        COPYONLY
    )
endforeach()

execute_process(
    COMMAND
        "${CMAKE_COMMAND}"
        -E
        env
        "QT_QPA_PLATFORM=offscreen"
        "QML_IMPORT_PATH=${QML_IMPORT_PATH}"
        "QML2_IMPORT_PATH=${QML_IMPORT_PATH}"
        "XDG_CONFIG_HOME=${TEST_ROOT}/config"
        "XDG_STATE_HOME=${TEST_ROOT}/state"
        "XDG_CACHE_HOME=${TEST_ROOT}/cache"
        "XDG_DATA_HOME=${TEST_ROOT}/data"
        "XDG_RUNTIME_DIR=${short_runtime}"
        "QS_DISABLE_CRASH_HANDLER=1"
        "${QUICKSHELL_EXECUTABLE}"
        --no-color
        -p
        "${test_config}/shell.qml"
    RESULT_VARIABLE quickshell_result
    OUTPUT_VARIABLE quickshell_output
    ERROR_VARIABLE quickshell_error
    TIMEOUT 20
)

set(quickshell_log "${quickshell_output}${quickshell_error}")
file(REMOVE_RECURSE "${TEST_ROOT}")
file(REMOVE_RECURSE "${short_runtime}")
message("${quickshell_log}")

if(NOT "${quickshell_result}" STREQUAL "0")
    message(FATAL_ERROR
        "Quickshell Hyprland source harness exited with ${quickshell_result}"
    )
endif()
if(quickshell_log MATCHES "HYPRLAND_SOURCE_FAIL")
    message(FATAL_ERROR "Quickshell Hyprland source harness reported failure")
endif()
if(NOT quickshell_log MATCHES "HYPRLAND_SOURCE_PASS")
    message(FATAL_ERROR "Quickshell Hyprland source harness did not pass")
endif()
