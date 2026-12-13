qt_add_library(hyprshelld-display-battery STATIC display_battery.cpp display_battery.h)
set_target_properties(hyprshelld-display-battery PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-display-battery PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-display-battery PUBLIC Qt6::Core Qt6::DBus)

qt_add_library(hyprshelld-battery-warnings STATIC battery_warnings.cpp battery_warnings.h)
target_link_libraries(hyprshelld-battery-warnings PUBLIC hyprshelld-display-battery)
