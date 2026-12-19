qt_add_library(hyprshelld-files-core STATIC
    file_model.cpp file_model.h document_opener.cpp document_opener.h)
target_include_directories(hyprshelld-files-core PUBLIC "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-files-core PUBLIC Qt6::Core PRIVATE Qt6::Concurrent PkgConfig::CalendarAppGio)

qt_add_executable(hyprshelld-files main.cpp)
qt_add_qml_module(hyprshelld-files
    URI HyprShelld.Files
    QML_FILES Main.qml FilesView.qml FileBrowser.qml FileIcon.qml FileDialogs.qml)
target_link_libraries(hyprshelld-files PRIVATE
    Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 hyprshelld-files-core
    hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH files_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-files PROPERTIES INSTALL_RPATH "\$ORIGIN/${files_library_path}")
install(TARGETS hyprshelld-files RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
