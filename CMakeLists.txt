cmake_minimum_required(VERSION 3.24)

project(
    HyprShelld
    DESCRIPTION "A cohesive desktop environment for Hyprland"
    LANGUAGES C CXX
)

include(GNUInstallDirs)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(
    HYPRSHELLD_SETTINGS_DESKTOP_ID
    "io.github.CoastLineSec.HyprShelld.Settings"
)

find_package(
    Qt6 6.8 REQUIRED
    COMPONENTS
        Core
        Concurrent
        DBus
        Gui
        Multimedia
        Network
        Qml
        Quick
        QuickControls2
        WaylandClient
        Test
)

option(HYPRSHELLD_REQUIRE_MAIL_RENDERER "Require Qt WebEngine for formatted email" OFF)
if(HYPRSHELLD_REQUIRE_MAIL_RENDERER)
    find_package(Qt6WebEngineQuick REQUIRED)
else()
    find_package(Qt6WebEngineQuick QUIET)
endif()

find_package(LibXml2 2.14 REQUIRED)
find_package(libzip CONFIG REQUIRED)
find_package(double-conversion CONFIG REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(Systemd REQUIRED IMPORTED_TARGET libsystemd>=257)
pkg_check_modules(PipeWire REQUIRED IMPORTED_TARGET libpipewire-0.3)

qt_standard_project_setup(REQUIRES 6.8)

set(QT_QML_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/src/qml")

find_program(
    QUICKSHELL_EXECUTABLE
    NAMES quickshell qs
    REQUIRED
)

# Night Light is implemented with the Hypr ecosystem's color-temperature
# daemon and its official Hyprland IPC client. Require the runtime tools while
# configuring and embed their resolved paths in configd; distribution packages
# must declare the matching package dependencies separately.
find_program(HYPRSUNSET_EXECUTABLE NAMES hyprsunset REQUIRED)
find_program(HYPRCTL_EXECUTABLE NAMES hyprctl REQUIRED)
find_program(PGREP_EXECUTABLE NAMES pgrep REQUIRED)
find_program(HYPRPAPER_EXECUTABLE NAMES hyprpaper REQUIRED)
find_program(HYPRPICKER_EXECUTABLE NAMES hyprpicker REQUIRED)
find_program(HYPRLOCK_EXECUTABLE NAMES hyprlock REQUIRED)
find_program(HYPRIDLE_EXECUTABLE NAMES hypridle REQUIRED)
# Hyprland's permission prompts require the upstream GUI helper.
find_program(HYPRLAND_DIALOG_EXECUTABLE NAMES hyprland-dialog REQUIRED)

include(CTest)

add_subdirectory(src)
add_subdirectory(data)

include(tools/install_manual.cmake)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
