pkg_check_modules(PulseAudio REQUIRED IMPORTED_TARGET libpulse libpulse-mainloop-glib)

qt_add_executable(hyprshelld-audiod main.cpp audio_endpoint.cpp audio_endpoint.h audio_service.h)
target_link_libraries(hyprshelld-audiod PRIVATE Qt6::Core Qt6::DBus PkgConfig::PulseAudio)
install(TARGETS hyprshelld-audiod RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
