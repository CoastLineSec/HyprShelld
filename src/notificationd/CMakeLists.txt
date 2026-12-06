qt_add_executable(hyprshelld-notificationd
    main.cpp
    notification_service.cpp notification_service.h
    history_preference.cpp history_preference.h
)
target_link_libraries(hyprshelld-notificationd PRIVATE Qt6::Core Qt6::DBus PkgConfig::Systemd)
install(TARGETS hyprshelld-notificationd RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
