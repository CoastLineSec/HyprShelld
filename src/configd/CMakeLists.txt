pkg_check_modules(ConfigGraphics REQUIRED IMPORTED_TARGET hyprgraphics>=0.9.0)
pkg_check_modules(ConfigGio REQUIRED IMPORTED_TARGET gio-2.0>=2.80)

qt_add_library(hyprshelld-time-zones STATIC time_zone_resolver.cpp time_zone_resolver.h)
target_include_directories(hyprshelld-time-zones PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-time-zones PUBLIC Qt6::Core)
qt_add_resources(hyprshelld-time-zones time_zone_boundaries
    PREFIX "/timezones"
    BASE "${PROJECT_SOURCE_DIR}/data/timezones"
    FILES "${PROJECT_SOURCE_DIR}/data/timezones/land.bin")

qt_add_library(
    hyprshelld-configd-core
    STATIC
        appearance_schedule.cpp
        appearance_schedule.h
        automatic_time_zone.cpp
        automatic_time_zone.h
        component_catalog_client.cpp
        component_catalog_client.h
        component_config_service.cpp
        component_config_service.h
        component_plugin_decisions.cpp
        component_store.cpp
        component_store.h
        config_service.cpp
        config_service.h
        config_store.cpp
        config_store.h
        desktop_appearance_observer.cpp
        desktop_appearance_observer.h
        geoclue_client.cpp
        geoclue_client.h
        hour_cycle_publisher.cpp
        hour_cycle_publisher.h
        hyprtoolkit_file.cpp
        hyprtoolkit_file.h
        hyprtoolkit_sync.cpp
        hyprtoolkit_sync.h
        hyprsunset_controller.cpp
        hyprsunset_controller.h
        legacy_workspace_settings.h
)

target_compile_definitions(
    hyprshelld-configd-core
    PRIVATE HYPRSHELLD_SETTINGS_DESKTOP_ID="${HYPRSHELLD_SETTINGS_DESKTOP_ID}"
)

target_include_directories(
    hyprshelld-configd-core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-configd-core
    PUBLIC
        Qt6::Core
        Qt6::DBus
        hyprshelld-time-zones
        hyprshelld-wall-clock
        hyprshelld-application-gate
        hyprshelld-component-core
        hyprshelld-color-core
        hyprshelld-lock-presentation
    PRIVATE
        PkgConfig::ConfigGraphics
        PkgConfig::ConfigGio
)

set(HYPRSHELLD_CONFIGD_ADAPTOR_SOURCES)
set(HYPRSHELLD_COMPONENT_CONFIG_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_CONFIGD_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
    config_service.h
    HyprShelld::ConfigService
    config1_adaptor
    Config1Adaptor
)

qt_add_dbus_adaptor(
    HYPRSHELLD_COMPONENT_CONFIG_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentConfig1.xml"
    component_config_service.h
    HyprShelld::ComponentConfigService
    component_config1_adaptor
    ComponentConfig1Adaptor
)

qt_add_executable(
    hyprshelld-configd
    main.cpp
    ${HYPRSHELLD_CONFIGD_ADAPTOR_SOURCES}
    ${HYPRSHELLD_COMPONENT_CONFIG_ADAPTOR_SOURCES}
)

target_compile_definitions(
    hyprshelld-configd
    PRIVATE
        HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/defaults/components.json"
        HYPRSUNSET_EXECUTABLE="${HYPRSUNSET_EXECUTABLE}"
        HYPRCTL_EXECUTABLE="${HYPRCTL_EXECUTABLE}"
        PGREP_EXECUTABLE="${PGREP_EXECUTABLE}"
        CONFIG_NOTIFICATION_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-notificationd"
        HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-wallpaper-image"
)

target_include_directories(
    hyprshelld-configd
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(
    hyprshelld-configd
    PRIVATE
        Qt6::Core
        Qt6::DBus
        hyprshelld-configd-core
        hyprshelld-battery-warnings
        hyprshelld-login-publication
)

install(
    TARGETS hyprshelld-configd
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
