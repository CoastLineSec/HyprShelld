qt_add_executable(hyprshelld-contacts main.cpp contacts_client.cpp contacts_client.h contact_photo.cpp contact_photo.h)
qt_add_qml_module(hyprshelld-contacts
    URI HyprShelld.Contacts
    QML_FILES Main.qml ContactsView.qml ContactCard.qml ContactEditor.qml ContactAvatar.qml PhotoDialog.qml ContactLibrary.qml)
target_compile_definitions(hyprshelld-contacts PRIVATE
    HYPRSHELLD_CONTACTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contactsd")
target_link_libraries(hyprshelld-contacts PRIVATE
    Qt6::Concurrent Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH contacts_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-contacts PROPERTIES INSTALL_RPATH "\$ORIGIN/${contacts_library_path}")
install(TARGETS hyprshelld-contacts RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
