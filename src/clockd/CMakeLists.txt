qt_add_library(hyprshelld-clock-core STATIC
    store.h store.cpp state_file.h alarms.h alarms.cpp sound.cpp sound.h stopwatch.cpp stopwatch.h focus.cpp focus.h protocol.h service.cpp service.h)
target_include_directories(hyprshelld-clock-core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-clock-core PUBLIC Qt6::Core Qt6::DBus PRIVATE Qt6::Multimedia)
qt_add_executable(hyprshelld-clockd main.cpp)
target_compile_definitions(hyprshelld-clockd PRIVATE
    CLOCK_BAR_PATH="${QUICKSHELL_EXECUTABLE}"
    CLOCK_APP_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-clock"
    CLOCK_NOTIFICATION_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-notificationd")
target_link_libraries(hyprshelld-clockd PRIVATE hyprshelld-application-gate hyprshelld-clock-core)
install(TARGETS hyprshelld-clockd RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
