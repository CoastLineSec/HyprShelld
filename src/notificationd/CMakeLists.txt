qt_add_executable(hyprshelld-notificationd main.cpp notification_service.cpp notification_service.h)
target_link_libraries(hyprshelld-notificationd PRIVATE Qt6::Core Qt6::DBus)
install(TARGETS hyprshelld-notificationd RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
