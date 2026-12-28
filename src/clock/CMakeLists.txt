qt_add_executable(hyprshelld-clock main.cpp)
qt_add_qml_module(hyprshelld-clock
    URI HyprShelld.Clock
    SOURCES world.h world.cpp
    QML_FILES Main.qml ClockView.qml TimerPage.qml AlarmPage.qml AlarmSound.qml StopwatchPage.qml WorldPage.qml WorldOverview.qml LocalFace.qml CityFace.qml FocusPage.qml ClockDial.qml)
target_include_directories(hyprshelld-clock PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-clock PRIVATE
    Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui hyprshelld-weather-core)
file(RELATIVE_PATH clock_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-clock PROPERTIES INSTALL_RPATH "$ORIGIN/${clock_library_path}")
install(TARGETS hyprshelld-clock RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
