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

qt_add_qml_module(
    hyprshelld-client
    SHARED
    URI HyprShelld.Client
    DEPENDENCIES QtQuick
    SOURCES
        accounts_client.cpp
        accounts_client.h
        color_client.cpp
        color_client.h
        screen_color_picker.cpp
        screen_color_picker.h
        component_config_client.cpp
        component_config_client.h
        component_manager_client.cpp
        component_manager_client.h
        component_runtime_client.cpp
        component_runtime_client.h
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
        idle_lock_client.cpp
        idle_lock_client.h
        login_client.cpp
        login_client.h
        login_startup_reporter.cpp
        login_startup_reporter.h
        notification_banner_client.cpp
        notification_banner_client.h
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
        wallpaper_client.cpp
        wallpaper_client.h
        wallpaper_presentation_client.cpp
        wallpaper_presentation_client.h
        wallpaper_library.cpp
        wallpaper_library.h
        shell_runtime_status.cpp
        shell_runtime_status.h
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
        HYPRCTL_EXECUTABLE="${HYPRCTL_EXECUTABLE}"
        HYPRSHELLD_SETTINGS_DESKTOP_ID="${HYPRSHELLD_SETTINGS_DESKTOP_ID}"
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
        Qt6::DBus
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        hyprshelld-component-core
        hyprshelld-color-core
        hyprshelld-hyprland-core
        hyprshelld-wallpaper-media
    PRIVATE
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
