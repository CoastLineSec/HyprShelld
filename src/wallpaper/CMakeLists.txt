pkg_check_modules(Hyprwire REQUIRED IMPORTED_TARGET hyprwire>=0.3.1)
qt_add_executable(hyprshelld-wallpaper-image image_main.cpp)
target_link_libraries(hyprshelld-wallpaper-image PRIVATE Qt6::Core Qt6::Gui hyprshelld-color-core)
install(TARGETS hyprshelld-wallpaper-image RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

qt_add_library(hyprshelld-wallpaper-media STATIC media_probe.cpp media_probe.h transition_images.cpp transition_images.h
    folder_probe.cpp folder_probe.h rotation.cpp rotation.h rotation_schedule.cpp rotation_schedule.h)
set_target_properties(hyprshelld-wallpaper-media PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-wallpaper-media PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-wallpaper-media PUBLIC Qt6::Core hyprshelld-hyprland-core hyprshelld-wall-clock)
target_compile_definitions(hyprshelld-wallpaper-media PRIVATE
    HYPRCTL_EXECUTABLE="${HYPRCTL_EXECUTABLE}"
    HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-wallpaper-image")
add_dependencies(hyprshelld-wallpaper-media hyprshelld-wallpaper-image)
find_program(HYPRWIRE_SCANNER_EXECUTABLE NAMES hyprwire-scanner REQUIRED)

set(wallpaper_protocol "${CMAKE_CURRENT_SOURCE_DIR}/protocols/hyprpaper_core.xml")
install(FILES "${wallpaper_protocol}" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/hyprshelld")
set(wallpaper_generated "${CMAKE_CURRENT_BINARY_DIR}/protocols")
file(MAKE_DIRECTORY "${wallpaper_generated}")
add_custom_command(
    OUTPUT
        "${wallpaper_generated}/hyprpaper_core-client.cpp"
        "${wallpaper_generated}/hyprpaper_core-client.hpp"
        "${wallpaper_generated}/hyprpaper_core-spec.hpp"
    COMMAND "${HYPRWIRE_SCANNER_EXECUTABLE}" --client
        "${wallpaper_protocol}" "${wallpaper_generated}"
    DEPENDS "${wallpaper_protocol}"
    VERBATIM
)

qt_add_executable(hyprshelld-wallpaper-ipc-worker
    hyprpaper_worker.cpp
    "${wallpaper_generated}/hyprpaper_core-client.cpp"
)
target_include_directories(hyprshelld-wallpaper-ipc-worker PRIVATE "${wallpaper_generated}")
target_link_libraries(hyprshelld-wallpaper-ipc-worker PRIVATE Qt6::Core PkgConfig::Hyprwire)
install(TARGETS hyprshelld-wallpaper-ipc-worker
    RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

qt_add_library(hyprshelld-wallpaper-ipc STATIC hyprpaper_client.cpp hyprpaper_client.h)
target_include_directories(hyprshelld-wallpaper-ipc PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-wallpaper-ipc PUBLIC Qt6::Core)
target_compile_definitions(hyprshelld-wallpaper-ipc PRIVATE
    HYPRSHELLD_WALLPAPER_IPC_WORKER="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-wallpaper-ipc-worker")
add_dependencies(hyprshelld-wallpaper-ipc hyprshelld-wallpaper-ipc-worker)

if(BUILD_TESTING)
    set(wallpaper_server_generated "${CMAKE_CURRENT_BINARY_DIR}/test-protocols")
    file(MAKE_DIRECTORY "${wallpaper_server_generated}")
    add_custom_command(
        OUTPUT
            "${wallpaper_server_generated}/hyprpaper_core-server.cpp"
            "${wallpaper_server_generated}/hyprpaper_core-server.hpp"
            "${wallpaper_server_generated}/hyprpaper_core-spec.hpp"
        COMMAND "${HYPRWIRE_SCANNER_EXECUTABLE}" "${wallpaper_protocol}"
            "${wallpaper_server_generated}"
        DEPENDS "${wallpaper_protocol}"
        VERBATIM
    )
    qt_add_library(hyprshelld-wallpaper-test-protocol STATIC
        "${wallpaper_server_generated}/hyprpaper_core-server.cpp")
    target_include_directories(hyprshelld-wallpaper-test-protocol PUBLIC "${wallpaper_server_generated}")
    target_link_libraries(hyprshelld-wallpaper-test-protocol PUBLIC PkgConfig::Hyprwire)
endif()
