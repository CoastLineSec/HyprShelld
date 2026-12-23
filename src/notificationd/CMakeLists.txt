qt_add_executable(hyprshelld-notificationd
    main.cpp
    notification_service.cpp notification_service.h
    history_preference.cpp history_preference.h
)
target_compile_definitions(hyprshelld-notificationd PRIVATE
    HYPRSHELLD_CONFIGD_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-configd"
    HYPRSHELLD_LOCK_NOTIFICATION_EXECUTABLE="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-lock-notification"
    HYPRSHELLD_WEATHERD_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-weatherd"
    HYPRSHELLD_CLOCKD_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-clockd"
    HYPRSHELLD_EMAILD_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-emaild"
    HYPRSHELLD_BARD_EXECUTABLE="${QUICKSHELL_EXECUTABLE}")
target_link_libraries(hyprshelld-notificationd PRIVATE Qt6::Core Qt6::DBus PkgConfig::Systemd hyprshelld-application-gate)
install(TARGETS hyprshelld-notificationd RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
