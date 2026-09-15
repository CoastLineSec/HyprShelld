# The profile and publication libraries are available to independent Settings
# through configd even when the optional machine-login package is absent.
qt_add_library(hyprshelld-login-profile STATIC profile.cpp profile.h)
target_include_directories(hyprshelld-login-profile PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-login-profile PUBLIC hyprshelld-lock-presentation hyprshelld-configd-core Qt6::Core)
set_target_properties(hyprshelld-login-profile PROPERTIES POSITION_INDEPENDENT_CODE ON)

qt_add_library(hyprshelld-login-publication STATIC publication.cpp publication.h)
target_include_directories(hyprshelld-login-publication PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-login-publication PUBLIC hyprshelld-login-profile Qt6::DBus)
set_target_properties(hyprshelld-login-publication PROPERTIES POSITION_INDEPENDENT_CODE ON)
qt_add_executable(hyprshelld-login-image asset_main.cpp)
target_include_directories(hyprshelld-login-image PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-login-image PRIVATE Qt6::Core Qt6::Gui)

qt_add_library(hyprshelld-login-system STATIC system_store.cpp system_store.h system_service.cpp system_service.h)
target_include_directories(hyprshelld-login-system PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-login-system PUBLIC Qt6::Core Qt6::DBus hyprshelld-login-profile)
qt_add_library(hyprshelld-login-snapshot STATIC public_snapshot.cpp public_snapshot.h)
target_include_directories(hyprshelld-login-snapshot PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-login-snapshot PUBLIC hyprshelld-login-profile)

qt_add_library(hyprshelld-login-startup STATIC startup_status.cpp startup_status.hpp)
target_include_directories(hyprshelld-login-startup PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(hyprshelld-login-startup PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_executable(hyprshelld-login-status status_helper.cpp)
target_link_libraries(hyprshelld-login-status PRIVATE hyprshelld-login-startup)

option(HYPRSHELLD_BUILD_LOGIN "Build the optional system login companion" OFF)
set(HYPRSHELLD_NATIVE_HYPRLOGIN "" CACHE FILEPATH "Qualified HyprShelld Hyprlogin derivative")

if(HYPRSHELLD_BUILD_LOGIN)
    # The qualified native startup-feedback contract uses this fixed entrypoint.
    # Do not install privileged machine integration into a per-user prefix.
    if(NOT CMAKE_INSTALL_PREFIX STREQUAL "/usr" OR
       NOT CMAKE_INSTALL_FULL_LIBEXECDIR STREQUAL "/usr/lib")
        message(FATAL_ERROR "The login companion requires /usr with CMAKE_INSTALL_LIBEXECDIR=lib")
    endif()
    if(NOT EXISTS "${HYPRSHELLD_NATIVE_HYPRLOGIN}")
        message(FATAL_ERROR "The login companion requires HYPRSHELLD_NATIVE_HYPRLOGIN")
    endif()
    execute_process(COMMAND "${HYPRSHELLD_NATIVE_HYPRLOGIN}" --hsd-controls-version
        OUTPUT_VARIABLE native_login_identity RESULT_VARIABLE native_login_result TIMEOUT 2)
    if(NOT native_login_result EQUAL 0 OR NOT native_login_identity STREQUAL
       "hyprshelld-native-controls-v1\n/usr/lib/hyprshelld/hyprshelld-lock-control\n")
        message(FATAL_ERROR "The native login build does not match the packaged controls helper")
    endif()
    execute_process(COMMAND "${HYPRSHELLD_NATIVE_HYPRLOGIN}" --hsd-login-version
        OUTPUT_VARIABLE native_login_startup RESULT_VARIABLE native_login_result TIMEOUT 2)
    if(NOT native_login_result EQUAL 0 OR NOT native_login_startup STREQUAL
       "hyprshelld-login-v1\n/usr/lib/hyprshelld/login-desktop-session\n")
        message(FATAL_ERROR "The native login build must include the qualified startup-feedback client")
    endif()
    add_executable(login-desktop-session desktop_session.cpp)
    target_link_libraries(login-desktop-session PRIVATE hyprshelld-login-startup)
    target_compile_definitions(login-desktop-session PRIVATE
        HSD_SESSION_CONFIG="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/login/desktop.lua")
    qt_add_executable(hyprshelld-login-system-helper system_main.cpp system_image.cpp)
    target_link_libraries(hyprshelld-login-system-helper PRIVATE hyprshelld-login-system)
    target_compile_definitions(hyprshelld-login-system-helper PRIVATE
        HYPRSHELLD_LOGIN_IMAGE_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-login-image"
        HYPRSHELLD_LOGIN_DATA_DIRECTORY="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/login"
        HYPRSHELLD_LOGIN_LIBEXEC_DIRECTORY="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld")
    qt_add_executable(hyprshelld-login-prepare prepare_main.cpp)
    target_link_libraries(hyprshelld-login-prepare PRIVATE hyprshelld-login-snapshot hyprshelld-hyprland-core Qt6::Gui)
    target_compile_definitions(hyprshelld-login-prepare PRIVATE
        HYPRCTL_EXECUTABLE="${HYPRCTL_EXECUTABLE}"
        HYPRSHELLD_WALLPAPER_IMAGE_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-wallpaper-image"
        HYPRSHELLD_LOCK_CLOCK_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-clock")
    install(TARGETS hyprshelld-login-system-helper hyprshelld-login-prepare hyprshelld-login-image
        RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld" COMPONENT Login EXCLUDE_FROM_ALL)
    install(TARGETS hyprshelld-login-status login-desktop-session
        RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld" COMPONENT Login EXCLUDE_FROM_ALL)
    install(PROGRAMS "${HYPRSHELLD_NATIVE_HYPRLOGIN}"
        DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld" RENAME hyprshelld-hyprlogin COMPONENT Login EXCLUDE_FROM_ALL)
    install(FILES "${PROJECT_SOURCE_DIR}/packaging/native/hyprlogin.LICENSE"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/hyprshelld-login" COMPONENT Login EXCLUDE_FROM_ALL)
endif()
