qt_add_library(hyprshelld-lock-presentation STATIC presentation.cpp presentation.h)
set_target_properties(hyprshelld-lock-presentation PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-lock-presentation PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-lock-presentation PUBLIC Qt6::Core hyprshelld-color-core hyprshelld-component-core)

qt_add_executable(hyprshelld-lock-clock clock_main.cpp
    ../qml/HyprShelld/UI/time_formatter.cpp ../qml/HyprShelld/UI/time_formatter.h)
target_link_libraries(hyprshelld-lock-clock PRIVATE Qt6::Qml hyprshelld-lock-presentation)
install(TARGETS hyprshelld-lock-clock RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

pkg_check_modules(LockPango REQUIRED IMPORTED_TARGET pangocairo)
qt_add_executable(hyprshelld-lock-notification notification_main.cpp)
target_include_directories(hyprshelld-lock-notification PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-lock-notification PRIVATE Qt6::DBus PkgConfig::LockPango hyprshelld-application-gate)
target_compile_definitions(hyprshelld-lock-notification PRIVATE
    HYPRSHELLD_NOTIFICATIOND_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-notificationd")
install(TARGETS hyprshelld-lock-notification RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

pkg_check_modules(LockFontconfig REQUIRED IMPORTED_TARGET fontconfig)
qt_add_executable(hyprshelld-lock-prepare prepare_main.cpp)
target_link_libraries(hyprshelld-lock-prepare PRIVATE Qt6::DBus Qt6::Gui PkgConfig::LockFontconfig hyprshelld-lock-presentation hyprshelld-hyprland-core)
target_compile_definitions(hyprshelld-lock-prepare PRIVATE
    HYPRCTL_EXECUTABLE="${HYPRCTL_EXECUTABLE}"
    HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-wallpaper-image"
    HYPRSHELLD_LOCK_CLOCK_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-clock"
    HYPRSHELLD_LOCK_NOTIFICATION_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-notification"
    HYPRSHELLD_SYSTEM_ICON_DIRECTORY="${CMAKE_INSTALL_FULL_DATADIR}/icons")
install(TARGETS hyprshelld-lock-prepare RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

qt_add_library(hyprshelld-lock-runtime STATIC lock_request.cpp lock_request.h)
set_target_properties(hyprshelld-lock-runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-lock-runtime PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-lock-runtime PUBLIC Qt6::Core Qt6::DBus)

qt_add_library(hyprshelld-lock-process STATIC lock_process.cpp lock_process.h)
set_target_properties(hyprshelld-lock-process PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-lock-process PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-lock-process PUBLIC Qt6::Core Qt6::Network)

qt_add_executable(hyprshelld-lock lock_main.cpp)
target_link_libraries(hyprshelld-lock PRIVATE hyprshelld-lock-runtime hyprshelld-lock-process)
target_compile_definitions(hyprshelld-lock PRIVATE
    HYPRSHELLD_HYPRLOCK_EXECUTABLE="${HYPRLOCK_EXECUTABLE}"
    HYPRSHELLD_NATIVE_HYPRLOCK_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-hyprlock"
    HYPRSHELLD_LOCK_CONTROL_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-control"
    HYPRSHELLD_LOCK_PREPARE_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-prepare"
    HYPRSHELLD_LOCK_FALLBACK_CONFIG="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/lock-login/hyprlock-fallback.conf")
install(TARGETS hyprshelld-lock RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

add_executable(hyprshelld-lock-hint lock_hint.cpp)
target_link_libraries(hyprshelld-lock-hint PRIVATE hyprshelld-lock-notify-protocol PkgConfig::Systemd)
install(TARGETS hyprshelld-lock-hint RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

set(HYPRSHELLD_NATIVE_HYPRLOCK "" CACHE FILEPATH "Qualified HyprShelld Hyprlock derivative to include in the installation")
if(HYPRSHELLD_NATIVE_HYPRLOCK)
    if(NOT EXISTS "${HYPRSHELLD_NATIVE_HYPRLOCK}")
        message(FATAL_ERROR "HYPRSHELLD_NATIVE_HYPRLOCK must name the qualified native build")
    endif()
    execute_process(COMMAND "${HYPRSHELLD_NATIVE_HYPRLOCK}" --hsd-controls-version
        OUTPUT_VARIABLE native_lock_identity RESULT_VARIABLE native_lock_result TIMEOUT 2)
    if(NOT native_lock_result EQUAL 0 OR NOT native_lock_identity STREQUAL
        "hyprshelld-native-controls-v1\n${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-control\n")
        message(FATAL_ERROR "The native lock build does not match this installation's controls helper path")
    endif()
    install(PROGRAMS "${HYPRSHELLD_NATIVE_HYPRLOCK}"
        DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld" RENAME hyprshelld-hyprlock)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/native/hyprlock.LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/hyprshelld")
endif()

qt_add_library(hyprshelld-lock-controls STATIC control_actions.cpp control_actions.h)
target_include_directories(hyprshelld-lock-controls PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-lock-controls PUBLIC Qt6::Core)
qt_add_executable(hyprshelld-lock-control control_main.cpp)
target_link_libraries(hyprshelld-lock-control PRIVATE hyprshelld-lock-controls Qt6::DBus)
install(TARGETS hyprshelld-lock-control RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

qt_add_library(hyprshelld-idle-runtime STATIC idle_process.cpp idle_process.h idle_controller.cpp idle_controller.h)
set_target_properties(hyprshelld-idle-runtime PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-idle-runtime PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-idle-runtime PUBLIC Qt6::Core Qt6::DBus hyprshelld-component-core)
qt_add_executable(hyprshelld-idle idle_main.cpp)
target_link_libraries(hyprshelld-idle PRIVATE hyprshelld-idle-runtime)
target_compile_definitions(hyprshelld-idle PRIVATE
    HYPRSHELLD_HYPRIDLE_EXECUTABLE="${HYPRIDLE_EXECUTABLE}"
    HYPRSHELLD_LOCK_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-lock")
install(TARGETS hyprshelld-idle RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

if(BUILD_TESTING)
    qt_add_executable(hyprshelld-lock-monitor-fixture ../../tests/lock_prepare_monitor_fixture.cpp)
    target_link_libraries(hyprshelld-lock-monitor-fixture PRIVATE Qt6::Core)
    qt_add_executable(hyprshelld-lock-prepare-fixture prepare_main.cpp)
    target_link_libraries(hyprshelld-lock-prepare-fixture PRIVATE Qt6::DBus Qt6::Gui PkgConfig::LockFontconfig hyprshelld-lock-presentation hyprshelld-hyprland-core)
    target_compile_definitions(hyprshelld-lock-prepare-fixture PRIVATE
        HYPRCTL_EXECUTABLE="$<TARGET_FILE:hyprshelld-lock-monitor-fixture>"
        HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE="$<TARGET_FILE:hyprshelld-wallpaper-image>"
        HYPRSHELLD_LOCK_CLOCK_EXECUTABLE="$<TARGET_FILE:hyprshelld-lock-clock>"
        HYPRSHELLD_LOCK_NOTIFICATION_EXECUTABLE="$<TARGET_FILE:hyprshelld-lock-notification>"
        HYPRSHELLD_SYSTEM_ICON_DIRECTORY="${CMAKE_INSTALL_FULL_DATADIR}/icons")
    add_dependencies(hyprshelld-lock-prepare-fixture hyprshelld-lock-monitor-fixture hyprshelld-wallpaper-image hyprshelld-lock-clock hyprshelld-lock-notification)
    qt_add_executable(hyprshelld-lock-prepare-test ../../tests/lock_prepare_test.cpp)
    target_link_libraries(hyprshelld-lock-prepare-test PRIVATE Qt6::DBus Qt6::Gui Qt6::Test hyprshelld-lock-presentation)
    target_compile_definitions(hyprshelld-lock-prepare-test PRIVATE
        LOCK_PREPARE_FIXTURE="$<TARGET_FILE:hyprshelld-lock-prepare-fixture>"
        LOCK_CLOCK_FIXTURE="$<TARGET_FILE:hyprshelld-lock-clock>")
    add_dependencies(hyprshelld-lock-prepare-test hyprshelld-lock-prepare-fixture)
    add_test(NAME lock-prepare COMMAND hyprshelld-lock-prepare-test)
    set_tests_properties(lock-prepare PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
