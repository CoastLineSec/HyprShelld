set(HYPRSHELLD_CONFIG_CLIENT_PROXY_SOURCES)

set(HYPRSHELLD_COORDINATOR_CLIENT_PROXY_SOURCES)

set(HYPRSHELLD_SEARCH_CLIENT_PROXY_SOURCES)

qt_add_dbus_interface(
    HYPRSHELLD_COORDINATOR_CLIENT_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Coordinator1.xml"
    coordinator1_interface
)

set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
    PROPERTIES
        INCLUDE "config/search_settings.h"
)

qt_add_dbus_interface(
    HYPRSHELLD_CONFIG_CLIENT_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
    config1_interface
)

set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
    PROPERTIES
        INCLUDE "searchd/search1_dbus_types.h"
)

qt_add_dbus_interface(
    HYPRSHELLD_SEARCH_CLIENT_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
    search1_interface
)

find_package(Qt6 REQUIRED COMPONENTS Concurrent)

pkg_check_modules(WaylandClient REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(UDev REQUIRED IMPORTED_TARGET libudev)
find_program(WAYLAND_SCANNER_EXECUTABLE NAMES wayland-scanner REQUIRED)
set(lock_protocol "${CMAKE_CURRENT_SOURCE_DIR}/protocols/hyprland-lock-notify-v1.xml")
set(lock_client_header "${CMAKE_CURRENT_BINARY_DIR}/hyprland-lock-notify-v1-client.h")
set(lock_protocol_code "${CMAKE_CURRENT_BINARY_DIR}/hyprland-lock-notify-v1.c")
add_custom_command(
    OUTPUT "${lock_client_header}" "${lock_protocol_code}"
    COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" client-header "${lock_protocol}" "${lock_client_header}"
    COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" private-code "${lock_protocol}" "${lock_protocol_code}"
    DEPENDS "${lock_protocol}"
    VERBATIM
)
add_library(hyprshelld-lock-notify-protocol STATIC "${lock_protocol_code}" "${lock_client_header}")
set_target_properties(hyprshelld-lock-notify-protocol PROPERTIES POSITION_INDEPENDENT_CODE ON AUTOMOC OFF)
target_include_directories(hyprshelld-lock-notify-protocol PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-lock-notify-protocol PUBLIC PkgConfig::WaylandClient)
install(FILES "${lock_protocol}" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/hyprshelld")

qt_add_qml_module(
    hyprshelld-client
    SHARED
    URI HyprShelld.Client
    DEPENDENCIES QtQuick
    SOURCES
        accounts_client.cpp
        accounts_client.h
        authentication_readiness.cpp
        authentication_readiness.h
        audio_client.cpp
        audio_client.h
        audio_settings_client.cpp
        audio_settings_client.h
        playback_client.cpp
        playback_client.h
        shared_calendar_choices.cpp
        shared_calendar_choices.h
        bar_agenda_reader.cpp
        bar_agenda_reader.h
        calendar_app_handoff.cpp
        calendar_app_handoff.h
        color_client.cpp
        color_client.h
        screen_color_picker.cpp
        screen_color_picker.h
        screen_portal.cpp
        screen_portal.h
        scratch_pad_client.cpp
        scratch_pad_client.h
        weather_client.h weather_client.cpp
        clock_client.h clock_client.cpp
        ${PROJECT_SOURCE_DIR}/src/configd/geoclue_client.h
        ${PROJECT_SOURCE_DIR}/src/configd/geoclue_client.cpp
        component_config_client.cpp
        component_config_client.h
        component_manager_client.cpp
        component_manager_client.h
        component_runtime_client.cpp
        component_runtime_client.h
        plugin_permission_client.cpp
        plugin_permission_client.h
        unit_converter_client.cpp
        unit_converter_client.h
        compositor_client.cpp
        compositor_client.h
        input_device_projection.cpp
        input_device_projection.h
        keyboard_shortcut_reference_model.cpp
        keyboard_shortcut_reference_model.h
        launcher_controller.cpp
        launcher_controller.h
        dock_settings_launcher.cpp
        dock_settings_launcher.h
        launcher_models.cpp
        launcher_models.h
        lock_client.h
        sleep_transition.cpp
        sleep_transition.h
        session_lock_state.cpp
        session_lock_state.h
        keep_awake.cpp
        keep_awake.h
        idle_lock_client.cpp
        idle_lock_client.h
        login_client.cpp
        login_client.h
        login_startup_reporter.cpp
        login_startup_reporter.h
        iwd_stations.cpp
        iwd_stations.h
        networkd_links.cpp
        networkd_links.h
        network_ip_client.cpp
        network_ip_client.h
        network_portal_client.cpp
        network_portal_client.h
        incoming_firewall_client.cpp
        incoming_firewall_client.h
        power_actions.cpp
        power_actions.h
        bluetooth_agent.cpp
        bluetooth_agent.h
        bluetooth_client.cpp
        bluetooth_client.h
        bluetooth_adapter_control.cpp
        bluetooth_discovery.cpp
        backlight.cpp
        backlight.h
        charge_limits.cpp
        charge_limits.h
        power_battery.cpp
        power_battery.h
        power_profiles.cpp
        power_profiles.h
        system_monitor_health.cpp
        system_monitor_sensors.cpp
        system_monitor_applications.cpp
        system_monitor_storage.cpp
        system_monitor_client.cpp
        system_monitor_client.h
        network_metrics_client.cpp
        network_metrics_client.h
        network_sharing_client.cpp
        network_sharing_client.h
        network_client.cpp
        network_client.h
        firewall_client.cpp
        firewall_client.h
        network_display_name.h
        wifi_backend.h
        wifi_client.cpp
        wifi_client.h
        nm_wifi_backend.cpp
        nm_wifi_backend.h
        iwd_wifi_backend.cpp
        iwd_wifi_backend.h
        notification_banner_client.cpp
        notification_banner_client.h
        notification_receiver_info.cpp
        notification_receiver_info.h
        tray_client.cpp
        tray_client.h
        search_result_model.cpp
        search_result_model.h
        searchd_controller.cpp
        searchd_controller.h
        searchd_surface_controller.cpp
        searchd_surface_controller.h
        compositor_option_catalog.cpp
        compositor_option_catalog.h
        compositor_snapshot_editor.cpp
        compositor_snapshot_editor.h
        coordinator_client.cpp
        coordinator_client.h
        config_client.cpp
        config_client.h
        maps.h
        maps.cpp
        wallpaper_client.cpp
        wallpaper_client.h
        wallpaper_presentation_client.cpp
        wallpaper_presentation_client.h
        wallpaper_library.cpp
        wallpaper_library.h
        shell_runtime_status.cpp
        shell_runtime_status.h
        clock_sync.cpp
        clock_sync.h
        manual_clock.cpp
        manual_clock.h
        system_time_locale.cpp
        system_time_locale.h
        time_format_sharing.cpp
        time_format_sharing.h
        hyprtoolkit_client.cpp
        hyprtoolkit_client.h
        theme_client.cpp
        theme_client.h
        system_time_zone.cpp
        system_time_zone.h
        time_zone_catalog.cpp
        time_zone_catalog.h
        ${HYPRSHELLD_COORDINATOR_CLIENT_PROXY_SOURCES}
        ${HYPRSHELLD_CONFIG_CLIENT_PROXY_SOURCES}
        ${HYPRSHELLD_SEARCH_CLIENT_PROXY_SOURCES}
)

target_include_directories(
    hyprshelld-client
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${PROJECT_SOURCE_DIR}/src"
)

file(RELATIVE_PATH builtin_wallpaper_relative_directory
    "${CMAKE_INSTALL_FULL_LIBDIR}"
    "${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/wallpaper/backgrounds")

target_compile_definitions(
    hyprshelld-client
    PRIVATE
        HYPRSHELLD_NOTIFICATIOND_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-notificationd"
        HYPRSHELLD_AUTH_AGENT="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-auth-agent"
        HYPRSHELLD_NETWORK_SHARING="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-network-sharing"
        HYPRSHELLD_IWD_ENROLL="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-iwd-enroll"
        HYPRSHELLD_NM_PROFILE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-nm-profile"
        HYPRSHELLD_NETWORK_PROFILE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-network-profile"
        HYPRSHELLD_AGENDA_READER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-agenda-read"
        HYPRSHELLD_AGENDA_EDITOR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-agenda-edit"
        HYPRCTL_EXECUTABLE="${HYPRCTL_EXECUTABLE}"
        HYPRSHELLD_SETTINGS_DESKTOP_ID="${HYPRSHELLD_SETTINGS_DESKTOP_ID}"
        WEATHER_INSTALL_DIR="${CMAKE_INSTALL_FULL_BINDIR}"
        CLOCK_INSTALL_DIR="${CMAKE_INSTALL_FULL_BINDIR}"
        HYPRSHELLD_NOTEPADD_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-notepadd"
        HYPRSHELLD_HYPRPICKER_EXECUTABLE="${HYPRPICKER_EXECUTABLE}"
        HYPRSHELLD_CLIENT_BUILD_DIRECTORY="$<TARGET_FILE_DIR:hyprshelld-client>"
        HYPRSHELLD_BUILTIN_WALLPAPER_SOURCE_DIRECTORY="${PROJECT_SOURCE_DIR}/data/wallpaper/backgrounds"
        HYPRSHELLD_BUILTIN_WALLPAPER_RELATIVE_DIRECTORY="${builtin_wallpaper_relative_directory}"
)

target_link_libraries(
    hyprshelld-client
    PUBLIC
        Qt6::Core
        hyprshelld-lock-runtime
        hyprshelld-login-profile
        hyprshelld-display-battery
        Qt6::DBus
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        hyprshelld-component-core
        hyprshelld-color-core
        hyprshelld-hyprland-core
        hyprshelld-wallpaper-media
    PRIVATE
        hyprshelld-hyprhwmon
        hyprshelld-network-metrics
        hyprshelld-lock-notify-protocol
        hyprshelld-idle-runtime
        hyprshelld-calendar-app-preference
        hyprshelld-application-gate
        hyprshelld-scratch-pad
        hyprshelld-weather-core
        hyprshelld-time-zones
        Qt6::Concurrent
        Qt6::Network
        PkgConfig::CalendarAppGio
        PkgConfig::UDev
        Qt6::WaylandClient
        ${CMAKE_DL_LIBS}
)

qt_query_qml_module(
    hyprshelld-client
    PLUGIN_TARGET module_plugin
    TARGET_PATH module_target_path
    QMLDIR module_qmldir
    TYPEINFO module_typeinfo
)

set(module_install_dir "${QT6_INSTALL_QML}/${module_target_path}")

if(IS_ABSOLUTE "${module_install_dir}")
    set(module_install_absolute "${module_install_dir}")
else()
    set(module_install_absolute "${CMAKE_INSTALL_PREFIX}/${module_install_dir}")
endif()

if(IS_ABSOLUTE "${CMAKE_INSTALL_LIBDIR}")
    set(library_install_absolute "${CMAKE_INSTALL_LIBDIR}")
else()
    set(library_install_absolute "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}")
endif()

file(
    RELATIVE_PATH module_library_path
    "${module_install_absolute}"
    "${library_install_absolute}"
)

set_target_properties(
    "${module_plugin}"
    PROPERTIES
        INSTALL_RPATH "\$ORIGIN/${module_library_path}"
)

install(
    TARGETS hyprshelld-client
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

install(
    TARGETS "${module_plugin}"
    ARCHIVE DESTINATION "${module_install_dir}"
    LIBRARY DESTINATION "${module_install_dir}"
    RUNTIME DESTINATION "${module_install_dir}"
)

install(
    FILES
        "${module_qmldir}"
        "${module_typeinfo}"
    DESTINATION "${module_install_dir}"
)
