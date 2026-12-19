qt_add_library(hyprshelld-contact-exchange STATIC mail_handoff.cpp mail_handoff.h contact_exchange_client.cpp contact_exchange_client.h)
target_compile_definitions(hyprshelld-contact-exchange PUBLIC
    HYPRSHELLD_EMAIL_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-email")
target_link_libraries(hyprshelld-contact-exchange PUBLIC Qt6::Core hyprshelld-vcard PRIVATE
    Qt6::Gui Qt6::Concurrent hyprshelld-application-gate)
target_include_directories(hyprshelld-contact-exchange PUBLIC "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")

qt_add_executable(hyprshelld-contacts main.cpp contacts_client.cpp contacts_client.h contact_photo.cpp contact_photo.h)
qt_add_qml_module(hyprshelld-contacts
    URI HyprShelld.Contacts
    QML_FILES Main.qml ContactsView.qml ContactCard.qml ContactEditor.qml ContactAvatar.qml PhotoDialog.qml ContactLibrary.qml ContactExchange.qml ContactMail.qml ContactBooks.qml ContactBookPreferences.qml)
target_compile_definitions(hyprshelld-contacts PRIVATE
    HYPRSHELLD_CONTACTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contactsd")
target_link_libraries(hyprshelld-contacts PRIVATE
    Qt6::Concurrent Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    hyprshelld-contact-exchange hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH contacts_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-contacts PROPERTIES INSTALL_RPATH "\$ORIGIN/${contacts_library_path}")
install(TARGETS hyprshelld-contacts RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
