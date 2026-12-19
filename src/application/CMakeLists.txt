qt_add_library(hyprshelld-application-gate STATIC
    first_party_application_gate.cpp first_party_application_gate.h
    session_bus_peer.cpp session_bus_peer.h mail_event.cpp mail_event.h
    mail_calendar_preferences.cpp mail_calendar_preferences.h
    mail_event_history.cpp mail_event_history.h)
target_compile_definitions(hyprshelld-application-gate PRIVATE
    HYPRSHELLD_CALENDARD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-calendard")
set_target_properties(hyprshelld-application-gate PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-application-gate PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-application-gate PUBLIC Qt6::Core Qt6::DBus hyprshelld-component-core PRIVATE PkgConfig::Systemd)

qt_add_library(hyprshelld-application-lifecycle STATIC
    first_party_application_lifecycle.cpp first_party_application_lifecycle.h)
target_include_directories(hyprshelld-application-lifecycle PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-application-lifecycle PUBLIC
    hyprshelld-application-gate Qt6::Core Qt6::DBus Qt6::Gui)

pkg_check_modules(CalendarAppGio REQUIRED IMPORTED_TARGET GLOBAL gio-unix-2.0>=2.80)
qt_add_library(hyprshelld-calendar-app-preference STATIC
    calendar_app_preference.cpp calendar_app_preference.h)
set_target_properties(hyprshelld-calendar-app-preference PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(hyprshelld-calendar-app-preference PUBLIC hyprshelld-application-gate PRIVATE PkgConfig::CalendarAppGio)

qt_add_library(hyprshelld-sync-conditions STATIC sync_conditions.cpp sync_conditions.h)
set_target_properties(hyprshelld-sync-conditions PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-sync-conditions PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-sync-conditions PUBLIC Qt6::Core Qt6::DBus)
