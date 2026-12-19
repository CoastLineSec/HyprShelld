qt_add_executable(hyprshelld-calendard main.cpp accounts_handoff.cpp accounts_handoff.h application_preferences.cpp
    application_preferences.h application_lifecycle.cpp application_lifecycle.h)
qt_add_qml_module(hyprshelld-calendard URI HyprShelld.Calendard
    QML_FILES Main.qml CalendarView.qml CalendarDateInput.qml CalendarButton.qml
        CalendarEventEditor.qml CalendarPreferences.qml CalendarTimeline.qml CalendarAgenda.qml CalendarEventRow.qml CalendarLayout.js)
target_link_libraries(hyprshelld-calendard PRIVATE Qt6::Concurrent Qt6::Gui Qt6::Qml Qt6::Quick
    Qt6::QuickControls2 hyprshelld-calendar hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
target_compile_definitions(hyprshelld-calendard PRIVATE
    HYPRSHELLD_EMAIL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-email"
    HYPRSHELLD_SETTINGS_EXECUTABLE_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-settings")
file(RELATIVE_PATH calendard_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-calendard PROPERTIES INSTALL_RPATH "\$ORIGIN/${calendard_library_path}")
install(TARGETS hyprshelld-calendard RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
