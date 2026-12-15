foreach(required_variable
        QUICKSHELL_EXECUTABLE
        QML_IMPORT_PATH
        SHARED_UI_SOURCE_DIR
        BARD_SOURCE_DIR
        TEST_BUILD_ROOT
        TEST_ROOT
        TEST_QML)
    if(NOT DEFINED ${required_variable}
            OR "${${required_variable}}" STREQUAL "")
        message(FATAL_ERROR "Missing ${required_variable}")
    endif()
endforeach()

get_filename_component(test_root_name "${TEST_ROOT}" NAME)
get_filename_component(test_root_parent "${TEST_ROOT}" DIRECTORY)
if(NOT test_root_name STREQUAL ".qch"
        OR NOT test_root_parent STREQUAL TEST_BUILD_ROOT)
    message(FATAL_ERROR "Refusing unsafe test root: ${TEST_ROOT}")
endif()

file(REMOVE_RECURSE "${TEST_ROOT}")
foreach(directory config state cache data runtime)
    file(MAKE_DIRECTORY "${TEST_ROOT}/${directory}")
endforeach()
file(
    CHMOD
    "${TEST_ROOT}/runtime"
    PERMISSIONS
        OWNER_READ
        OWNER_WRITE
        OWNER_EXECUTE
)

set(test_config "${TEST_ROOT}/fixture")
file(MAKE_DIRECTORY "${test_config}/bard/components")
configure_file("${TEST_QML}" "${test_config}/shell.qml" COPYONLY)
configure_file(
    "${BARD_SOURCE_DIR}/WorkspaceProjection.js"
    "${test_config}/bard/WorkspaceProjection.js"
    COPYONLY
)
configure_file(
    "${BARD_SOURCE_DIR}/HyprlandWorkspaceProtocol.js"
    "${test_config}/bard/HyprlandWorkspaceProtocol.js"
    COPYONLY
)
foreach(source_file
        BarComponentHost.qml
        ComponentFactory.qml
        BuiltinComponentFactory.qml
        DeclarativeComponentFactory.qml
        LauncherButtonComponent.qml
        ActiveWindowComponent.qml
        TimeComponent.qml
        WorkspaceSwitcherComponent.qml)
    configure_file(
        "${BARD_SOURCE_DIR}/components/${source_file}"
        "${test_config}/bard/components/${source_file}"
        COPYONLY
    )
endforeach()

execute_process(
    COMMAND
        "${CMAKE_COMMAND}"
        -E
        env
        "QT_QPA_PLATFORM=offscreen"
        "QML_IMPORT_PATH=${test_config}:${QML_IMPORT_PATH}"
        "QML2_IMPORT_PATH=${test_config}:${QML_IMPORT_PATH}"
        "XDG_CONFIG_HOME=${TEST_ROOT}/config"
        "XDG_STATE_HOME=${TEST_ROOT}/state"
        "XDG_CACHE_HOME=${TEST_ROOT}/cache"
        "XDG_DATA_HOME=${TEST_ROOT}/data"
        "XDG_RUNTIME_DIR=${TEST_ROOT}/runtime"
        "QS_DISABLE_CRASH_HANDLER=1"
        "${QUICKSHELL_EXECUTABLE}"
        --no-color
        -p
        "${test_config}/shell.qml"
    RESULT_VARIABLE quickshell_result
    OUTPUT_VARIABLE quickshell_output
    ERROR_VARIABLE quickshell_error
    TIMEOUT 12
)

set(quickshell_log "${quickshell_output}${quickshell_error}")
file(REMOVE_RECURSE "${TEST_ROOT}")
message("${quickshell_log}")

if(NOT "${quickshell_result}" STREQUAL "0")
    message(FATAL_ERROR
        "Quickshell component-host harness exited with ${quickshell_result}"
    )
endif()
if(quickshell_log MATCHES "COMPONENT_HOSTS_FAIL")
    message(FATAL_ERROR "Quickshell component-host harness reported failure")
endif()
if(NOT quickshell_log MATCHES "COMPONENT_HOSTS_PASS")
    message(FATAL_ERROR "Quickshell component-host harness did not pass")
endif()
