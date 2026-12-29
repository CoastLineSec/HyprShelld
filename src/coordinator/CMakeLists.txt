qt_add_library(
    hyprshelld-coordinator-core
    STATIC
        components/unit_converter_service.cpp
        components/unit_converter_service.h
        components/temperature_worker_job.cpp
        components/temperature_worker_job.h
        components/area_catalog.cpp
        components/area_catalog.h
        components/portal_area_provider.cpp
        components/portal_area_provider.h
        components/plugin_permission_service.cpp
        components/plugin_permission_service.h
        coordinator_policy.cpp
        coordinator_policy.h
        coordinator_service.cpp
        coordinator_service.h
        components/component_plan_builder.cpp
        components/component_plan_builder.h
        components/component_plan_controller.cpp
        components/component_plan_controller.h
        components/component_plan_hydrator.cpp
        components/component_plan_hydrator.h
        components/component_plan_source.cpp
        components/component_plan_source.h
        components/component_runtime_service.cpp
        components/component_runtime_service.h
        components/component_runtime_health_store.cpp
        components/component_runtime_health_store.h
        systemd_user_manager.cpp
        systemd_user_manager.h
        ../wallpaper/wallpaper_controller.cpp
        ../wallpaper/wallpaper_controller.h
)

target_include_directories(
    hyprshelld-coordinator-core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${PROJECT_SOURCE_DIR}/src"
        "${PROJECT_SOURCE_DIR}/src/wallpaper"
)

target_link_libraries(
    hyprshelld-coordinator-core
    PUBLIC
        Qt6::Core
        Qt6::DBus
        hyprshelld-component-core
        hyprshelld-idle-runtime
        hyprshelld-wallpaper-ipc
        hyprshelld-wallpaper-media
        Qt6::Network
        hyprshelld-application-gate
)

target_compile_definitions(hyprshelld-coordinator-core PRIVATE
    HYPRSHELLD_CONVERTER_RUNNER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-converter-runner"
    HYPRSHELLD_PERMISSION_BAR_EXECUTABLE="${QUICKSHELL_EXECUTABLE}"
    HYPRSHELLD_PERMISSION_SETTINGS_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-settings")

set(HYPRSHELLD_COORDINATOR_ADAPTOR_SOURCES)
set(HYPRSHELLD_COMPONENT_RUNTIME_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_COORDINATOR_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Coordinator1.xml"
    coordinator_service.h
    HyprShelld::CoordinatorService
    coordinator1_adaptor
    Coordinator1Adaptor
)

qt_add_dbus_adaptor(
    HYPRSHELLD_COMPONENT_RUNTIME_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentRuntime1.xml"
    components/component_runtime_service.h
    HyprShelld::ComponentRuntimeService
    component_runtime1_adaptor
    ComponentRuntime1Adaptor
)

qt_add_library(
    hyprshelld-coordinator-entry STATIC
    coordinator_entry.cpp
    coordinator_entry.h
    ${HYPRSHELLD_COORDINATOR_ADAPTOR_SOURCES}
    ${HYPRSHELLD_COMPONENT_RUNTIME_ADAPTOR_SOURCES}
)

target_include_directories(
    hyprshelld-coordinator-entry
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(
    hyprshelld-coordinator-entry
    PUBLIC
        Qt6::Core
        Qt6::DBus
        hyprshelld-coordinator-core
        hyprshelld-application-gate
    PRIVATE
        PkgConfig::Systemd
)

qt_add_executable(hyprshelld main.cpp)
target_link_libraries(hyprshelld PRIVATE hyprshelld-coordinator-entry)

install(
    TARGETS hyprshelld
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
