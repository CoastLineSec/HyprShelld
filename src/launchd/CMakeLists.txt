qt_add_library(
    hyprshelld-launchd-core
    STATIC
        application_category.cpp
        application_category.h
        application_ranker.cpp
        application_ranker.h
        application_record.cpp
        application_record.h
        launcher_core.cpp
        launcher_core.h
)

set_target_properties(
    hyprshelld-launchd-core
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-launchd-core
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-launchd-core
    PUBLIC
        Qt6::Core
)

pkg_check_modules(
    Gio
    REQUIRED
    IMPORTED_TARGET
    gio-2.0>=2.80
    gio-unix-2.0>=2.80
)

qt_add_library(
    hyprshelld-launchd-gio
    STATIC
        gio_application_adapter.cpp
        gio_application_adapter.h
        gio_application_monitor.cpp
        gio_application_monitor.h
)

set_target_properties(
    hyprshelld-launchd-gio
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-launchd-gio
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-launchd-gio
    PUBLIC
        hyprshelld-launchd-core
    PRIVATE
        PkgConfig::Gio
)

qt_add_library(
    hyprshelld-launchd-service
    STATIC
        launcher1_dbus_types.h
        launcher_favorites_observer.cpp
        launcher_favorites_observer.h
        launcher_service.cpp
        launcher_service.h
)

set_target_properties(
    hyprshelld-launchd-service
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-launchd-service
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-launchd-service
    PUBLIC
        hyprshelld-launchd-core
        Qt6::Core
        Qt6::DBus
)

set(HYPRSHELLD_LAUNCHER_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_LAUNCHER_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Launcher1.xml"
    launcher_service.h
    HyprShelld::Launchd::LauncherService
    launcher1_adaptor
    Launcher1Adaptor
)

qt_add_executable(
    hyprshelld-launchd
    main.cpp
    ${HYPRSHELLD_LAUNCHER_ADAPTOR_SOURCES}
)

target_include_directories(
    hyprshelld-launchd
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(
    hyprshelld-launchd
    PRIVATE
        hyprshelld-launchd-gio
        hyprshelld-launchd-service
        Qt6::Core
        Qt6::DBus
)

install(
    TARGETS hyprshelld-launchd
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
