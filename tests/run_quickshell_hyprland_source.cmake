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
function(require_layer_binding file)
    file(READ "${BARD_SOURCE_DIR}/${file}" content)
    string(REGEX REPLACE "[ \t\r\n]+" " " content "${content}")
    foreach(binding IN LISTS ARGN)
        string(FIND "${content}" "${binding}" found)
        if(found LESS 0)
            message(FATAL_ERROR "Missing notification surface binding in ${file}: ${binding}")
        endif()
    endforeach()
endfunction()

require_layer_binding(shell.qml
    "target: NotificationBannerClient property: \"enabled\" value: presentation.enabled }"
    "enabled: root.desktopVisible && ConfigClient.available outputAvailable:"
    "fullscreen: hyprlandWorkspaceSource.coveringModeForOutput(root.bannerOutput) === 2"
    "centerOpen: root.popoutOpen && root.popoutSource?.outputName === root.bannerOutput && root.popoutKind === BarWidgetPopout.Notifications"
    "notification: root.bannerNotice"
    "panel: root.bannerHost?.panelBounds"
    "NotificationCorner { id: corner"
    "yieldToCard: barSurface.outputName === root.bannerOutput && presentation.shieldPanel"
    "placement: presentation")
require_layer_binding(BarPopoutSurface.qml
    "WlrLayershell.layer: root.yieldToCard ? WlrLayer.Top : WlrLayer.Overlay")
require_layer_binding(NotificationCorner.qml
    "readonly property var notice: placement.cornerNotice"
    "visible: permitted && (!!notice || card.progress > 0)"
    "notice: root.permitted ? root.notice : null"
    "implicitHeight: placement.surfaceHeight"
    "NotificationCard { id: card width: parent.width height: implicitHeight"
    "WlrLayershell.keyboardFocus: WlrKeyboardFocus.None"
    "mask: Region { ButtonRegion { bounds: root.placement.blockBody ? Qt.rect(0, 0, card.width, card.height) : Qt.rect(0, 0, 0, 0)"
    "ButtonRegion { bounds: card.actionRect(0) }")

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
