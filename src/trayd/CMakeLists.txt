qt_add_executable(hyprshelld-trayd
    main.cpp
    tray_service.cpp tray_service.h
    status_notifier_watcher.cpp status_notifier_watcher.h
    tray_item.cpp tray_item.h
)
target_link_libraries(hyprshelld-trayd PRIVATE Qt6::Core Qt6::DBus PkgConfig::Systemd)
install(TARGETS hyprshelld-trayd RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
