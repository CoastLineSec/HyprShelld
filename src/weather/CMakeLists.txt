qt_add_executable(hyprshelld-weather main.cpp)
target_compile_definitions(hyprshelld-weather PRIVATE WEATHER_LAUNCHER_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-weather")
qt_add_qml_module(hyprshelld-weather
    URI HyprShelld.Weather
    SOURCES maps.cpp maps.h
    QML_FILES WeatherMap.qml MapLand.js Main.qml WeatherView.qml WeatherPreferences.qml HourlyStrip.qml Conditions.qml WeatherSky.qml WeatherWeek.qml Forecast.qml ForecastGraph.qml WeatherAlerts.qml WeatherDetails.qml WeatherOutlook.qml WeatherExplore.qml
    RESOURCES
        sky/halo.png sky/stars.png sky/cumulus.png sky/sunlight.png sky/stratus.png
        sky/ridge0.png sky/ridge1.png sky/ridge2.png sky/mist.png
        sky/rain.png sky/snow.png sky/lightning.png)
target_include_directories(hyprshelld-weather PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-weather PRIVATE
    Qt6::Network Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH weather_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-weather PROPERTIES INSTALL_RPATH "$ORIGIN/${weather_library_path}")
install(TARGETS hyprshelld-weather RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
