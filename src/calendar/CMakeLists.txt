find_package(PkgConfig REQUIRED)
pkg_check_modules(CALENDAR_EDS REQUIRED IMPORTED_TARGET GLOBAL
    libecal-2.0>=3.50 libedataserver-1.2>=3.50 libical-glib>=4.0)
qt_add_library(hyprshelld-calendar STATIC
    calendar_event.cpp calendar_event.h
    calendar_read.cpp calendar_read.h
    calendar_controller.cpp calendar_controller.h)
set_target_properties(hyprshelld-calendar PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-calendar PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-calendar PUBLIC Qt6::Core PRIVATE PkgConfig::CALENDAR_EDS hyprshelld-application-gate)

qt_add_executable(hyprshelld-agenda-read agenda_read_main.cpp)
target_link_libraries(hyprshelld-agenda-read PRIVATE hyprshelld-calendar PkgConfig::CALENDAR_EDS)
install(TARGETS hyprshelld-agenda-read RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

qt_add_executable(hyprshelld-agenda-edit agenda_edit_main.cpp)
target_link_libraries(hyprshelld-agenda-edit PRIVATE hyprshelld-calendar hyprshelld-application-gate
    hyprshelld-calendar-app-preference)
install(TARGETS hyprshelld-agenda-edit RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
