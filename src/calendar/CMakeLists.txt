find_package(PkgConfig REQUIRED)
pkg_check_modules(CALENDAR_EDS REQUIRED IMPORTED_TARGET GLOBAL
    libecal-2.0>=3.50 libedataserver-1.2>=3.50 libical-glib>=4.0)
qt_add_library(hyprshelld-calendar STATIC
    calendar_event.cpp calendar_event.h
    calendar_controller.cpp calendar_controller.h)
set_target_properties(hyprshelld-calendar PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-calendar PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-calendar PUBLIC Qt6::Core PRIVATE PkgConfig::CALENDAR_EDS)
