foreach(required IN ITEMS
    CMAKE_EXECUTABLE
    DBUS_RUN_SESSION
    BUSCTL
    SOURCE_ACTIVATION_FILE
    FIXTURE_DIRECTORY
    INSTALL_LAUNCHD_EXECUTABLE
    BUILD_LAUNCHD_EXECUTABLE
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
set(system_data "${FIXTURE_DIRECTORY}/system-data")
set(service_directory "${data_home}/dbus-1/services")
file(MAKE_DIRECTORY
    "${service_directory}"
    "${config_home}"
    "${state_home}"
    "${system_data}"
)

file(READ "${SOURCE_ACTIVATION_FILE}" activation)
set(expected "Exec=${INSTALL_LAUNCHD_EXECUTABLE}")
set(replacement "Exec=${BUILD_LAUNCHD_EXECUTABLE}")
string(FIND "${activation}" "${expected}" position)
if(position EQUAL -1)
    message(FATAL_ERROR
        "Launcher1 activation file does not contain the packaged Exec contract: ${expected}"
    )
endif()
string(REPLACE "${expected}" "${replacement}" activation "${activation}")
file(WRITE
    "${service_directory}/org.hyprshelld.Launcher1.service"
    "${activation}"
)

# Use only the fixture activation directory. This proves Launcher1 activation
# without allowing a host-installed Config1 service to satisfy Launchd's
# optional favorites observer on the private bus.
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

set(response_file "${FIXTURE_DIRECTORY}/response.txt")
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
        "G_DEBUG=fatal-warnings"
        "${DBUS_RUN_SESSION}"
        "--config-file=${bus_config}"
        --
        /bin/sh
        "${ACTIVATION_DRIVER}"
        "${BUSCTL}"
        "${response_file}"
        "${stopped_file}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 15
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "Private-bus Launcher1 activation failed\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()
if(NOT EXISTS "${response_file}")
    message(FATAL_ERROR "Private-bus activation did not produce a response")
endif()
file(READ "${response_file}" response)
string(STRIP "${response}" response)
if(NOT response MATCHES
    "^sts \"(initializing|ready|degraded|unavailable)\" [0-9]+ \"(none|monitor-unavailable|source-unavailable|invalid-catalog|generation-exhausted)\"$"
)
    message(FATAL_ERROR "Unexpected activated catalog response: ${response}")
endif()
if(NOT EXISTS "${stopped_file}")
    message(FATAL_ERROR "Activated launchd did not terminate with the private bus")
endif()
