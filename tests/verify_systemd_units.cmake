foreach(required IN ITEMS
    SYSTEMD_ANALYZE
    SOURCE_UNIT_DIRECTORY
    VERIFY_DIRECTORY
    COORDINATOR_EXECUTABLE
    AUTH_AGENT_EXECUTABLE
    CONFIGD_EXECUTABLE
    COMPONENTD_EXECUTABLE
    COMPOSITORD_EXECUTABLE
    SEARCHD_EXECUTABLE
    TRAYD_EXECUTABLE
    USAGE_EXECUTABLE
    AUDIOD_EXECUTABLE
    COLORD_EXECUTABLE
    THEMED_EXECUTABLE
    ACCOUNTSD_EXECUTABLE
    CALENDARD_EXECUTABLE
    EMAIL_EXECUTABLE
    CONTACTS_EXECUTABLE
    FILES_EXECUTABLE
    NOTEPADD_EXECUTABLE
    FILESD_EXECUTABLE
    EMAILD_EXECUTABLE
    CONTACTSD_EXECUTABLE
    WALLPAPER_IMAGE_EXECUTABLE
    HYPRPAPER_EXECUTABLE
    LOCK_EXECUTABLE
    LOCK_HINT_EXECUTABLE
    IDLE_EXECUTABLE
    QUICKSHELL_EXECUTABLE
    BARD_DIRECTORY
    LAUNCHERD_DIRECTORY
    SURFACED_DIRECTORY
)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Missing required argument: ${required}")
    endif()
endforeach()

set(units
    hyprshelld.target
    session-hyprshelld.slice
    session-hyprshelld-components.slice
    hyprshelld.service
    hyprshelld-auth-agent.service
    hyprshelld-configd.service
    hyprshelld-componentd.service
    hyprshelld-compositord.service
    hyprshelld-searchd.service
    hyprshelld-network-usage.service
    hyprshelld-network-usage-expire.service
    hyprshelld-network-usage-expire.timer
    hyprshelld-colord.service
    hyprshelld-themed.service
    hyprshelld-accountsd.service
    hyprshelld-calendard.service
    hyprshelld-email.service
    hyprshelld-contacts.service
    hyprshelld-files.service
    hyprshelld-notepadd.service
    hyprshelld-weather.service
    hyprshelld-clock.service
    hyprshelld-calculatord.service
    hyprshelld-filesd.timer
    hyprshelld-filesd.service
    hyprshelld-emaild.service
    hyprshelld-contactsd.service
    hyprshelld-weatherd.service
    hyprshelld-clockd.service
    hyprshelld-bard.service
    hyprshelld-launcherd.service
    hyprshelld-dockd.service
    hyprshelld-trayd.service
    hyprshelld-audiod.service
    hyprshelld-surfaced.service
    hyprshelld-hyprpaper.service
    hyprshelld-lock.service
    hyprshelld-lock-hint.service
    hyprshelld-hypridle.service
)

file(REMOVE_RECURSE "${VERIFY_DIRECTORY}")
file(MAKE_DIRECTORY "${VERIFY_DIRECTORY}")

foreach(unit IN LISTS units)
    set(source "${SOURCE_UNIT_DIRECTORY}/${unit}")
    if(NOT EXISTS "${source}")
        message(FATAL_ERROR "Generated unit is missing: ${source}")
    endif()
    file(COPY "${source}" DESTINATION "${VERIFY_DIRECTORY}")
endforeach()

function(quoted_systemd_argument output value)
    string(REPLACE "\\" "\\\\" escaped "${value}")
    string(REPLACE "\"" "\\\"" escaped "${escaped}")
    set(${output} "\"${escaped}\"" PARENT_SCOPE)
endfunction()

quoted_systemd_argument(coordinator "${COORDINATOR_EXECUTABLE}")
quoted_systemd_argument(auth_agent "${AUTH_AGENT_EXECUTABLE}")
quoted_systemd_argument(configd "${CONFIGD_EXECUTABLE}")
quoted_systemd_argument(componentd "${COMPONENTD_EXECUTABLE}")
quoted_systemd_argument(compositord "${COMPOSITORD_EXECUTABLE}")
quoted_systemd_argument(searchd "${SEARCHD_EXECUTABLE}")
quoted_systemd_argument(trayd "${TRAYD_EXECUTABLE}")
quoted_systemd_argument(audiod "${AUDIOD_EXECUTABLE}")
quoted_systemd_argument(colord "${COLORD_EXECUTABLE}")
quoted_systemd_argument(themed "${THEMED_EXECUTABLE}")
quoted_systemd_argument(accountsd "${ACCOUNTSD_EXECUTABLE}")
quoted_systemd_argument(calendard "${CALENDARD_EXECUTABLE}")
quoted_systemd_argument(email "${EMAIL_EXECUTABLE}")
quoted_systemd_argument(contacts "${CONTACTS_EXECUTABLE}")
quoted_systemd_argument(files "${FILES_EXECUTABLE}")
quoted_systemd_argument(notepadd "${NOTEPADD_EXECUTABLE}")
quoted_systemd_argument(weather "${WEATHER_EXECUTABLE}")
quoted_systemd_argument(clock "${CLOCK_EXECUTABLE}")
quoted_systemd_argument(calculatord "${CALCULATOR_EXECUTABLE}")
quoted_systemd_argument(filesd "${FILESD_EXECUTABLE}")
quoted_systemd_argument(emaild "${EMAILD_EXECUTABLE}")
quoted_systemd_argument(contactsd "${CONTACTSD_EXECUTABLE}")
quoted_systemd_argument(weatherd "${WEATHERD_EXECUTABLE}")
quoted_systemd_argument(clockd "${CLOCKD_EXECUTABLE}")
quoted_systemd_argument(wallpaper_image "${WALLPAPER_IMAGE_EXECUTABLE}")
quoted_systemd_argument(hyprpaper "${HYPRPAPER_EXECUTABLE}")
quoted_systemd_argument(lock "${LOCK_EXECUTABLE}")
quoted_systemd_argument(lock_hint "${LOCK_HINT_EXECUTABLE}")
quoted_systemd_argument(idle "${IDLE_EXECUTABLE}")
quoted_systemd_argument(quickshell "${QUICKSHELL_EXECUTABLE}")
quoted_systemd_argument(bard "${BARD_DIRECTORY}")
quoted_systemd_argument(dockd "${DOCKD_DIRECTORY}")
quoted_systemd_argument(launcherd "${LAUNCHERD_DIRECTORY}")
quoted_systemd_argument(surfaced "${SURFACED_DIRECTORY}")

foreach(service IN ITEMS
    hyprshelld
    hyprshelld-auth-agent
    hyprshelld-configd
    hyprshelld-componentd
    hyprshelld-compositord
    hyprshelld-searchd
    hyprshelld-colord
    hyprshelld-themed
    hyprshelld-accountsd
    hyprshelld-calendard
    hyprshelld-email
    hyprshelld-contacts
    hyprshelld-files
    hyprshelld-notepadd
    hyprshelld-weather
    hyprshelld-clock
    hyprshelld-calculatord
    hyprshelld-filesd
    hyprshelld-emaild
    hyprshelld-contactsd
    hyprshelld-weatherd
    hyprshelld-clockd
    hyprshelld-bard
    hyprshelld-launcherd
    hyprshelld-dockd
    hyprshelld-trayd
    hyprshelld-audiod
    hyprshelld-surfaced
    hyprshelld-hyprpaper
    hyprshelld-lock
    hyprshelld-lock-hint
    hyprshelld-hypridle
)
    file(MAKE_DIRECTORY "${VERIFY_DIRECTORY}/${service}.service.d")
endforeach()

file(WRITE "${VERIFY_DIRECTORY}/hyprshelld.service.d/verify.conf"
    "[Service]\nExecStartPre=\nExecStart=\nExecStart=${coordinator}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-auth-agent.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${auth_agent} --ensure\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-configd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${configd}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-componentd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${componentd}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-compositord.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${compositord}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-searchd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${searchd}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-trayd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${trayd}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-audiod.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${audiod}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-colord.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${colord}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-themed.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${themed}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-accountsd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${accountsd}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-calendard.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${calendard} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-email.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${email} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-emaild.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${emaild}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-contacts.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${contacts} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-files.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${files} --run-service\n"
    "ExecStopPost=\nExecStopPost=${files} --lock-secret\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-notepadd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${notepadd} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-weather.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${weather} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-clock.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${clock} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-calculatord.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${calculatord} --run-service\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-filesd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${filesd}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-contactsd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${contactsd}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-weatherd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${weatherd}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-clockd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${clockd}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-bard.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${quickshell} --path ${bard}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-dockd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${quickshell} --path ${dockd}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-launcherd.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${quickshell} --path ${launcherd}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-surfaced.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${quickshell} --path ${surfaced}\n"
)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-hyprpaper.service.d/verify.conf"
    "[Service]\nExecStartPre=\nExecStartPre=${wallpaper_image} --check-start\nExecStart=\nExecStart=${hyprpaper}\nExecStartPost=\nExecStartPost=${wallpaper_image} --pin-socket\nExecStopPost=\nExecStopPost=${wallpaper_image} --release-socket\n"
)

quoted_systemd_argument(usage "${USAGE_EXECUTABLE}")
foreach(name IN ITEMS hyprshelld-network-usage hyprshelld-network-usage-expire)
    file(MAKE_DIRECTORY "${VERIFY_DIRECTORY}/${name}.service.d")
    set(arguments "")
    if(name STREQUAL "hyprshelld-network-usage-expire")
        set(arguments " --prune")
    endif()
    file(WRITE "${VERIFY_DIRECTORY}/${name}.service.d/verify.conf"
        "[Service]\nExecStart=\nExecStart=${usage}${arguments}\n")
endforeach()

set(unit_paths)
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-lock-hint.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${lock_hint}\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-lock.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${lock} --run\n")
file(WRITE "${VERIFY_DIRECTORY}/hyprshelld-hypridle.service.d/verify.conf"
    "[Service]\nExecStart=\nExecStart=${idle} --run\n")
foreach(unit IN LISTS units)
    list(APPEND unit_paths "${VERIFY_DIRECTORY}/${unit}")
endforeach()

execute_process(
    COMMAND
        "${SYSTEMD_ANALYZE}"
        --user
        --recursive-errors=yes
        --man=no
        --generators=no
        verify
        ${unit_paths}
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT 20
)

if(NOT result EQUAL 0)
    message(FATAL_ERROR
        "systemd-analyze rejected the generated user units\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()

string(STRIP "${output}" output)
string(STRIP "${error}" error)
if(NOT output STREQUAL "" OR NOT error STREQUAL "")
    message(FATAL_ERROR
        "systemd-analyze produced unexpected diagnostics\n"
        "stdout:\n${output}\n"
        "stderr:\n${error}"
    )
endif()
