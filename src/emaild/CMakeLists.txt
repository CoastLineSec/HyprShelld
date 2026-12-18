qt_add_library(hyprshelld-email-mime STATIC ../email_mime.cpp ../email_mime.h)
set_target_properties(hyprshelld-email-mime PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-email-mime PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-email-mime PUBLIC Qt6::Core)

qt_add_library(hyprshelld-email-html STATIC email_html.cpp email_html.h)
target_include_directories(hyprshelld-email-html PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-email-html PUBLIC Qt6::Core PRIVATE LibXml2::LibXml2)

qt_add_library(hyprshelld-emaild-core STATIC
    email_storage.cpp email_storage.h
    outbound_message.cpp outbound_message.h
    email_quiescence_recovery.cpp email_quiescence_recovery.h
    email_credential_lease_client.cpp email_credential_lease_client.h
    mail_endpoint.h
    api_mail_adapter.cpp api_mail_adapter.h
    smtp_adapter.cpp smtp_adapter.h
    graph_submission.cpp graph_submission.h
    camel_imap_adapter.cpp camel_imap_adapter.h
    mail_notifications.cpp mail_notifications.h
    sync_schedule.cpp sync_schedule.h
    sync_conditions.cpp sync_conditions.h
    imap_sync_coordinator.cpp imap_sync_coordinator.h
    email_engine_service.cpp email_engine_service.h)
set_target_properties(hyprshelld-emaild-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-emaild-core PUBLIC
    "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
pkg_get_variable(emaild_camel_provider_dir camel-1.2 camel_providerdir)
target_compile_definitions(hyprshelld-emaild-core PRIVATE
    HYPRSHELLD_CAMEL_PROVIDER_DIR="${emaild_camel_provider_dir}"
    HYPRSHELLD_EMAIL_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-email"
    HYPRSHELLD_ACCOUNTSD_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-accountsd")
target_link_libraries(hyprshelld-emaild-core PUBLIC Qt6::Core Qt6::DBus Qt6::Network
    PRIVATE hyprshelld-email-html hyprshelld-email-mime SQLite3::SQLite3 PkgConfig::Systemd PkgConfig::ACCOUNTS_CAMEL hyprshelld-application-gate)

qt_add_dbus_adaptor(email1_adaptor_sources
    "${CMAKE_CURRENT_SOURCE_DIR}/org.hyprshelld.Email1.xml"
    email_engine_service.h HyprShelld::Emaild::EmailEngineService
    email1_adaptor Email1Adaptor)
qt_add_executable(hyprshelld-emaild main.cpp ${email1_adaptor_sources})
target_include_directories(hyprshelld-emaild PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(hyprshelld-emaild PRIVATE
    HYPRSHELLD_NOTIFICATIOND_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-notificationd")
target_link_libraries(hyprshelld-emaild PRIVATE
    hyprshelld-emaild-core hyprshelld-application-gate)
install(TARGETS hyprshelld-emaild RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
