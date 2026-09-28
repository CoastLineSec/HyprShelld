foreach(required IN ITEMS
    CMAKE_EXECUTABLE
    DBUS_RUN_SESSION
    BUSCTL
    SOURCE_ACTIVATION_FILE
    FIXTURE_DIRECTORY
    INSTALL_COMPONENTD_EXECUTABLE
    TEST_COMPONENTD_EXECUTABLE
    ACTIVATION_DRIVER
)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Missing required argument: ${required}")
    endif()
endforeach()

file(REMOVE_RECURSE "${FIXTURE_DIRECTORY}")
set(data_home "${FIXTURE_DIRECTORY}/data")
set(config_home "${FIXTURE_DIRECTORY}/config")
set(state_home "${FIXTURE_DIRECTORY}/state")
set(runtime_home "${FIXTURE_DIRECTORY}/runtime")
set(system_data "${FIXTURE_DIRECTORY}/system-data")
set(service_directory "${data_home}/dbus-1/services")
file(MAKE_DIRECTORY
    "${service_directory}"
    "${config_home}"
    "${state_home}"
    "${runtime_home}"
    "${system_data}"
)
file(CHMOD "${runtime_home}"
    PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE
)

set(stale_data_staging
    "${data_home}/hyprshelld/components/.staging/stale"
)
set(stale_data_trash
    "${data_home}/hyprshelld/components/.trash/stale"
)
set(stale_state_trash
    "${state_home}/hyprshelld/componentd/.trash/stale"
)
set(orphan_versions
    "${data_home}/hyprshelld/components/org.example.orphan/versions/1.0.0"
)
foreach(stale IN ITEMS
    "${stale_data_staging}"
    "${stale_data_trash}"
    "${stale_state_trash}"
    "${orphan_versions}"
)
    file(MAKE_DIRECTORY "${stale}")
    file(WRITE "${stale}/leftover" "stale\n")
endforeach()

file(READ "${SOURCE_ACTIVATION_FILE}" activation)
set(expected "Exec=${INSTALL_COMPONENTD_EXECUTABLE}")
set(replacement "Exec=${TEST_COMPONENTD_EXECUTABLE}")
string(FIND "${activation}" "${expected}" position)
if(position EQUAL -1)
    message(FATAL_ERROR
        "ComponentManager1 activation file does not contain the packaged Exec contract: ${expected}"
    )
endif()
string(REPLACE "${expected}" "${replacement}" activation "${activation}")
# The private bus has no matching systemd user manager. Exercise the packaged
# Exec activation path directly; the SystemdService contract is covered by the
# dedicated unit/activation-file tests.
string(REGEX REPLACE "\nSystemdService=[^\n]*" "" activation "${activation}")
file(WRITE
    "${service_directory}/org.hyprshelld.ComponentManager1.service"
    "${activation}"
)
set(bus_config "${FIXTURE_DIRECTORY}/session.conf")
file(WRITE "${bus_config}"
    "<!DOCTYPE busconfig PUBLIC \"-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN\" \"http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd\">\n"
    "<busconfig>\n"
    "  <type>session</type>\n"
    "  <keep_umask/>\n"
    "  <listen>unix:tmpdir=/tmp</listen>\n"
    "  <auth>EXTERNAL</auth>\n"
    "  <servicedir>${service_directory}</servicedir>\n"
    "  <policy context=\"default\">\n"
    "    <allow send_destination=\"*\" eavesdrop=\"true\"/>\n"
    "    <allow eavesdrop=\"true\"/>\n"
    "    <allow own=\"*\"/>\n"
    "  </policy>\n"
    "</busconfig>\n"
)

set(list_response_file "${FIXTURE_DIRECTORY}/list-response.txt")
set(property_response_file "${FIXTURE_DIRECTORY}/property-response.txt")
set(stopped_file "${FIXTURE_DIRECTORY}/stopped.txt")

execute_process(
    COMMAND
        "${CMAKE_EXECUTABLE}"
        -E
        env
        "XDG_DATA_HOME=${data_home}"
        "XDG_DATA_DIRS=${system_data}"
        "XDG_CONFIG_HOME=${config_home}"
        "XDG_STATE_HOME=${state_home}"
        "XDG_RUNTIME_DIR=${runtime_home}"
        "${DBUS_RUN_SESSION}"
        "--config-file=${bus_config}"
        --
        /bin/sh
        "${ACTIVATION_DRIVER}"
        "${BUSCTL}"
        "${list_response_file}"
        "${property_response_file}"
        "${stopped_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 15
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Private-bus ComponentManager1 activation failed\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()

foreach(stale IN ITEMS
    "${stale_data_staging}/leftover"
    "${stale_data_trash}/leftover"
    "${stale_state_trash}/leftover"
    "${orphan_versions}"
)
    if(EXISTS "${stale}" OR IS_SYMLINK "${stale}")
        message(FATAL_ERROR
            "Activated componentd did not recover stale package state: ${stale}"
        )
    endif()
endforeach()

foreach(response_file IN ITEMS
    "${list_response_file}"
    "${property_response_file}"
)
    if(NOT EXISTS "${response_file}")
        message(FATAL_ERROR
            "Private-bus activation did not produce: ${response_file}"
        )
    endif()
endforeach()

file(READ "${list_response_file}" list_response)
string(STRIP "${list_response}" list_response)
if(NOT list_response MATCHES
    "^ass 5 \"io\\.github\\.coastlinesec\\.hyprshelld\\.calendard\" \"io\\.github\\.coastlinesec\\.hyprshelld\\.emaild\" \"io\\.github\\.coastlinesec\\.hyprshelld\\.launcher\" \"io\\.github\\.coastlinesec\\.hyprshelld\\.time\" \"io\\.github\\.coastlinesec\\.hyprshelld\\.workspace-switcher\" \"([0-9a-f]+)\"$"
)
    message(FATAL_ERROR
        "Unexpected activated ListComponents response: ${list_response}"
    )
endif()
set(list_digest "${CMAKE_MATCH_1}")
string(LENGTH "${list_digest}" list_digest_length)
if(NOT list_digest_length EQUAL 64)
    message(FATAL_ERROR
        "Activated catalog digest is not an exact SHA-256: ${list_digest}"
    )
endif()

file(READ "${property_response_file}" property_response)
string(STRIP "${property_response}" property_response)
if(NOT property_response MATCHES "^s \"([0-9a-f]+)\"$")
    message(FATAL_ERROR
        "Unexpected activated CatalogDigest response: ${property_response}"
    )
endif()
if(NOT CMAKE_MATCH_1 STREQUAL list_digest)
    message(FATAL_ERROR
        "Activated catalog digest changed between the typed list and property replies"
    )
endif()

if(NOT EXISTS "${stopped_file}")
    message(FATAL_ERROR
        "Activated componentd did not terminate with the private bus"
    )
endif()
