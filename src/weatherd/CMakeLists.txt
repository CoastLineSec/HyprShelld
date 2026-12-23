qt_add_library(hyprshelld-weather-core STATIC forecast.h forecast.cpp places.cpp places.h engine.cpp engine.h feed.h feed.cpp storage.h storage.cpp
    alerts.cpp alerts.h notice.cpp notice.h watch_request.h outlook.cpp outlook.h
    explore.h explore.cpp astronomy.cpp astronomy.h ../configd/appearance_schedule.cpp)
set_target_properties(hyprshelld-weather-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-weather-core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-weather-core PUBLIC Qt6::Core Qt6::Network hyprshelld-time-zones hyprshelld-sync-conditions)

target_link_libraries(hyprshelld-weather-core PUBLIC hyprshelld-application-gate)
target_compile_definitions(hyprshelld-weather-core PRIVATE
    WEATHER_NOTIFICATIOND_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-notificationd")

qt_add_executable(hyprshelld-weatherd main.cpp)
target_compile_definitions(hyprshelld-weatherd PRIVATE
    WEATHER_BAR_PATH="${QUICKSHELL_EXECUTABLE}"
    WEATHER_CLOCK_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-clock"
    WEATHER_SETTINGS_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-settings"
    WEATHER_APP_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-weather")
target_link_libraries(hyprshelld-weatherd PRIVATE hyprshelld-application-gate hyprshelld-weather-core)
install(TARGETS hyprshelld-weatherd RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
