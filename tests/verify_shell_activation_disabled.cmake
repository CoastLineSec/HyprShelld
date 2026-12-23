execute_process(
    COMMAND "${BUSCTL}" --user --json=short call org.freedesktop.DBus /org/freedesktop/DBus
        org.freedesktop.DBus ListActivatableNames
    RESULT_VARIABLE result
    OUTPUT_VARIABLE activatable
    ERROR_VARIABLE error
    TIMEOUT 2
)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Could not list staged activation names: ${error}")
endif()

# These descriptors confirm the bus loaded the staged service directory.
foreach(name IN ITEMS org.hyprshelld.Accounts1 org.hyprshelld.Email1 org.hyprshelld.Contacts1)
    string(FIND "${activatable}" "\"${name}\"" name_position)
    if(name_position EQUAL -1)
        message(FATAL_ERROR "Independent application activation is missing: ${name}")
    endif()
endforeach()

# These applications start only through their checked launchers.
foreach(name IN ITEMS org.hyprshelld.FilesApp1 org.hyprshelld.Notepadd1 org.hyprshelld.WeatherApp1)
    string(FIND "${activatable}" "\"${name}\"" name_position)
    if(NOT name_position EQUAL -1)
        message(FATAL_ERROR "${name} must not be directly activatable over D-Bus")
    endif()
endforeach()

list(APPEND SHELL_BUS_NAMES org.hyprshelld.Coordinator1 org.freedesktop.Notifications)
foreach(name IN LISTS SHELL_BUS_NAMES)
    string(FIND "${activatable}" "\"${name}\"" name_position)
    if(NOT name_position EQUAL -1)
        message(FATAL_ERROR "A shell member is still activatable over D-Bus: ${name}")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env LC_ALL=C
            "${BUSCTL}" --user call org.freedesktop.DBus /org/freedesktop/DBus org.freedesktop.DBus
            StartServiceByName su "${name}" 0
        RESULT_VARIABLE result
        ERROR_VARIABLE error
        TIMEOUT 1
    )
    if(result EQUAL 0 OR NOT error MATCHES "not provided by any .service files")
        message(FATAL_ERROR "The stopped shell member ${name} did not reject activation: ${error}")
    endif()
endforeach()
