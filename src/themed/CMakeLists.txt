pkg_check_modules(ThemeGio REQUIRED IMPORTED_TARGET gio-2.0>=2.80)
qt_add_executable(hyprshelld-themed
    main.cpp ownership.cpp ownership.h theme_service.cpp theme_service.h desktop_preference.cpp desktop_preference.h)
target_link_libraries(hyprshelld-themed PRIVATE Qt6::Core Qt6::DBus PkgConfig::ThemeGio)
install(TARGETS hyprshelld-themed RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
