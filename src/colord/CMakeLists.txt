qt_add_library(hyprshelld-colord-core STATIC color_service.cpp color_service.h)
set_target_properties(hyprshelld-colord-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-colord-core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-colord-core PUBLIC Qt6::Core Qt6::DBus hyprshelld-color-core hyprshelld-component-core)
target_compile_definitions(hyprshelld-colord-core PRIVATE
    HYPRSHELLD_COLOR_IMAGE_EXECUTABLE="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-wallpaper-image")
qt_add_dbus_adaptor(color_adaptor_sources
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Color1.xml"
    color_service.h HyprShelld::ColorService color1_adaptor Color1Adaptor)
qt_add_executable(hyprshelld-colord main.cpp ${color_adaptor_sources})
target_include_directories(hyprshelld-colord PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-colord PRIVATE hyprshelld-colord-core)
install(TARGETS hyprshelld-colord RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
qt_add_executable(hyprshelld-colors colors_main.cpp)
target_link_libraries(hyprshelld-colors PRIVATE hyprshelld-color-core Qt6::DBus)
install(TARGETS hyprshelld-colors RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
