pkg_check_modules(Enchant REQUIRED IMPORTED_TARGET enchant-2)
pkg_check_modules(EmailIcal REQUIRED IMPORTED_TARGET libical>=4.0)

qt_add_library(hyprshelld-email-client STATIC
    email_spelling.cpp email_spelling.h
    email_format_editor.cpp email_format_editor.h
    spelling_dictionary.cpp spelling_dictionary.h
    attachment_export.cpp attachment_export.h
    attachment_pdf.cpp attachment_pdf.h
    attachment_calendar.cpp attachment_calendar.h
    confirmation_event.cpp confirmation_event.h
    draft_message.cpp draft_message.h
    local_file.cpp local_file.h
    message_import.cpp message_import.h
    mailto_link.cpp mailto_link.h
    message_preview.cpp message_preview.h message_link.h
    reply_message.cpp reply_message.h
    email_attachments.cpp email_attachments.h
    email_contacts.cpp email_contacts.h
    email_client.cpp email_client.h)
set_target_properties(hyprshelld-email-client PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-email-client PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-email-client PUBLIC Qt6::Core Qt6::DBus
    PRIVATE PkgConfig::EmailIcal PkgConfig::Enchant hyprshelld-email-html hyprshelld-email-mime hyprshelld-application-gate hyprshelld-calendar-app-preference Qt6::Concurrent Qt6::Gui Qt6::Quick PkgConfig::PopplerCpp PkgConfig::ACCOUNTS_CAMEL)
target_compile_definitions(hyprshelld-email-client PRIVATE
    HYPRSHELLD_AGENDA_EDITOR="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-agenda-edit"
    HYPRSHELLD_CONTACTS_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contacts"
    HYPRSHELLD_CONTACTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contactsd"
    HYPRSHELLD_EMAILD_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-emaild"
    HYPRSHELLD_SETTINGS_EXECUTABLE_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-settings")

qt_add_executable(hyprshelld-email
    main.cpp
    application_lifecycle.cpp application_lifecycle.h)

if(TARGET Qt6::WebEngineQuick)
    qt_add_library(hyprshelld-mail-renderer STATIC mail_profile.cpp mail_profile.h)
    target_link_libraries(hyprshelld-mail-renderer PUBLIC Qt6::WebEngineQuick PRIVATE hyprshelld-email-html)
    target_compile_definitions(hyprshelld-email PRIVATE HYPRSHELLD_MAIL_WEBENGINE)
    target_link_libraries(hyprshelld-email PRIVATE hyprshelld-mail-renderer)
    qt_add_resources(hyprshelld-email mail_document PREFIX "/mail" FILES MailDocument.qml)
else()
    message(STATUS "Emaild will use plain text because compatible Qt WebEngine Quick was not found")
endif()

target_compile_definitions(hyprshelld-email PRIVATE
    HYPRSHELLD_CALENDARD_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-calendard"
    HYPRSHELLD_CONTACTS_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contacts"
    HYPRSHELLD_EMAIL_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-email")

qt_add_qml_module(hyprshelld-email
    URI HyprShelld.Email
    QML_FILES
        Main.qml
        EmailView.qml
        EmailMessagePreview.qml
        EmailDrafts.qml
        EmailTemplates.qml
        EmailComposer.qml
        EmailFormattingButton.qml
        EmailSignatures.js
        EmailDraftSignature.qml
        EmailSignaturePreferences.qml
        EmailSpelling.qml
        EmailSpellingMarks.qml
        EmailSendReview.qml
        EmailScheduleEditor.qml
        EmailSnoozeDialog.qml
        EmailOutbox.qml
        EmailDraftActions.qml
        EmailRecipientField.qml
        EmailRecipientPreferences.qml
        EmailRecipients.js
        EmailAttachmentBar.qml
        EmailAttachmentReminder.js
        EmailReceivedAttachments.qml
        EmailAttachmentSave.qml
        EmailAttachmentViewer.qml
        EmailState.qml
        EmailIcon.qml
        EmailAvatar.qml
        EmailHighlight.qml
        EmailSidebar.qml
        EmailMessageList.qml
        EmailSearchDialog.qml
        EmailOrganization.qml
        EmailReader.qml
        EmailLinkReview.qml
        EmailContactDialog.qml
        EmailReplyDialog.qml
        EmailMailtoDialog.qml
        EmailIdentityBox.qml
        EmailFormattedBody.qml
        EmailPreferences.qml
        EmailMailboxOptions.qml
        EmailSyncPreferences.qml
        EmailButton.qml)

target_link_libraries(hyprshelld-email PRIVATE
    Qt6::DBus
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
    hyprshelld-email-client
    hyprshelld-application-lifecycle
    hyprshelld-client
    hyprshelld-ui)
file(RELATIVE_PATH email_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-email PROPERTIES
    INSTALL_RPATH "\$ORIGIN/${email_library_path}")
install(TARGETS hyprshelld-email RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
