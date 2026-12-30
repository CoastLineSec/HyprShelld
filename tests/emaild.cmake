qt_add_executable(hyprshelld-email-spelling-test email_spelling_dictionary_test.cpp)
target_compile_definitions(hyprshelld-email-spelling-test PRIVATE
    HYPRSHELLD_SPELLING_IMPORTS="${QT_QML_OUTPUT_DIRECTORY}"
    HYPRSHELLD_SPELLING_VIEW="${PROJECT_SOURCE_DIR}/src/email/EmailSpelling.qml")
target_link_libraries(hyprshelld-email-spelling-test PRIVATE
    hyprshelld-email-client hyprshelld-spelling hyprshelld-ui Qt6::Quick Qt6::Test)
add_test(NAME email-spelling COMMAND hyprshelld-email-spelling-test)
set_tests_properties(email-spelling PROPERTIES TIMEOUT 30 LABELS email
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")

qt_add_executable(hyprshelld-emaild-storage-test emaild_storage_test.cpp)
target_include_directories(hyprshelld-emaild-storage-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-emaild-storage-test PRIVATE
    hyprshelld-emaild-core Qt6::Test SQLite3::SQLite3)
add_test(NAME emaild-storage COMMAND hyprshelld-emaild-storage-test)
set_tests_properties(emaild-storage PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-emaild-search-performance-test emaild_search_performance_test.cpp)
target_include_directories(hyprshelld-emaild-search-performance-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-emaild-search-performance-test PRIVATE
    hyprshelld-emaild-core Qt6::Test SQLite3::SQLite3)
add_test(NAME emaild-search-performance COMMAND hyprshelld-emaild-search-performance-test)
set_tests_properties(emaild-search-performance PROPERTIES TIMEOUT 60)

foreach(kind IN ITEMS outbound-message delivery)
    string(REPLACE "-" "_" test_source "${kind}")
    qt_add_executable(hyprshelld-emaild-${kind}-test emaild_${test_source}_test.cpp)
    target_link_libraries(hyprshelld-emaild-${kind}-test PRIVATE
        hyprshelld-emaild-core Qt6::Test)
    add_test(NAME emaild-${kind} COMMAND hyprshelld-emaild-${kind}-test)
    set_tests_properties(emaild-${kind} PROPERTIES TIMEOUT 45 LABELS email)
endforeach()
target_compile_definitions(hyprshelld-emaild-outbound-message-test PRIVATE
    HYPRSHELLD_OUTBOUND_PYTHON="$<TARGET_FILE:Python3::Interpreter>"
    HYPRSHELLD_OUTBOUND_REOPEN="${CMAKE_CURRENT_SOURCE_DIR}/emaild_outbound_reopen.py")

find_program(HYPRSHELLD_EMAILD_DBUS_RUN_SESSION NAMES dbus-run-session REQUIRED)
foreach(kind IN ITEMS sync-conditions background-sync notifications imap-sync sync-coordinator api-mail smtp smtp-send html)
    string(REPLACE "-" "_" test_source "${kind}")
    qt_add_executable(hyprshelld-emaild-${kind}-test emaild_${test_source}_test.cpp)
    target_link_libraries(hyprshelld-emaild-${kind}-test PRIVATE
        hyprshelld-emaild-core PkgConfig::ACCOUNTS_CAMEL Qt6::Test)
    add_test(NAME emaild-${kind} COMMAND
        "${HYPRSHELLD_EMAILD_DBUS_RUN_SESSION}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        -- "$<TARGET_FILE:hyprshelld-emaild-${kind}-test>")
    set_tests_properties(emaild-${kind} PROPERTIES TIMEOUT 90 LABELS email)
endforeach()
target_link_libraries(hyprshelld-emaild-background-sync-test PRIVATE hyprshelld-email-client Qt6::Gui)
target_link_libraries(hyprshelld-emaild-notifications-test PRIVATE hyprshelld-email-client Qt6::Gui)
target_compile_definitions(hyprshelld-emaild-notifications-test PRIVATE
    HYPRSHELLD_TEST_NOTIFICATIOND="$<TARGET_FILE:hyprshelld-notification-fixture>")
add_dependencies(hyprshelld-emaild-notifications-test hyprshelld-notification-fixture)
set_tests_properties(emaild-smtp-send PROPERTIES TIMEOUT 180)
set_tests_properties(emaild-imap-sync PROPERTIES TIMEOUT 270)
qt_add_dbus_adaptor(email_test_adaptor
    "${PROJECT_SOURCE_DIR}/src/emaild/org.hyprshelld.Email1.xml"
    email_engine_service.h HyprShelld::Emaild::EmailEngineService
    email1_test_adaptor Email1Adaptor)
target_sources(hyprshelld-emaild-imap-sync-test PRIVATE ${email_test_adaptor})
target_include_directories(hyprshelld-emaild-imap-sync-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-emaild-imap-sync-test PRIVATE hyprshelld-email-client Qt6::Gui)
qt_add_dbus_adaptor(api_test_adaptor
    "${PROJECT_SOURCE_DIR}/src/emaild/org.hyprshelld.Email1.xml"
    email_engine_service.h HyprShelld::Emaild::EmailEngineService
    api_test_adaptor Email1Adaptor)
target_sources(hyprshelld-emaild-api-mail-test PRIVATE ${api_test_adaptor})
target_include_directories(hyprshelld-emaild-api-mail-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-emaild-api-mail-test PRIVATE hyprshelld-email-client Qt6::Gui)
qt_add_dbus_adaptor(smtp_test_adaptor
    "${PROJECT_SOURCE_DIR}/src/emaild/org.hyprshelld.Email1.xml"
    email_engine_service.h HyprShelld::Emaild::EmailEngineService
    smtp_test_adaptor Email1Adaptor)
target_sources(hyprshelld-emaild-smtp-send-test PRIVATE ${smtp_test_adaptor})
target_include_directories(hyprshelld-emaild-smtp-send-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-emaild-smtp-send-test PRIVATE hyprshelld-email-client Qt6::Gui)
foreach(kind IN ITEMS smtp smtp-send)
    target_compile_definitions(hyprshelld-emaild-${kind}-test PRIVATE
        HYPRSHELLD_TEST_PYTHON="${Python3_EXECUTABLE}"
        HYPRSHELLD_TEST_OPENSSL="${HYPRSHELLD_TEST_OPENSSL}"
        HYPRSHELLD_EMAILD_SMTP_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/emaild/smtp_server.py"
        HYPRSHELLD_EMAILD_IMAP_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/emaild/imap_server.py")
endforeach()
target_compile_definitions(hyprshelld-emaild-imap-sync-test PRIVATE
    HYPRSHELLD_TEST_PYTHON="${Python3_EXECUTABLE}"
    HYPRSHELLD_TEST_OPENSSL="${HYPRSHELLD_TEST_OPENSSL}"
    HYPRSHELLD_EMAILD_IMAP_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/emaild/imap_server.py")

qt_add_executable(hyprshelld-emaild-authorization-test
    emaild_authorization_test.cpp)
target_include_directories(hyprshelld-emaild-authorization-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-emaild-authorization-test PRIVATE
    hyprshelld-emaild-core Qt6::DBus Qt6::Test)
foreach(kind IN ITEMS service overlap)
    set(mailbox_target "hyprshelld-emaild-mailbox-${kind}-test")
    qt_add_executable(${mailbox_target} emaild_mailbox_${kind}_test.cpp emaild_mailbox_fixture.h)
    target_include_directories(${mailbox_target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(${mailbox_target} PRIVATE
        hyprshelld-emaild-core hyprshelld-email-client Qt6::Test SQLite3::SQLite3)
    add_test(NAME emaild-mailbox-${kind} COMMAND
        "${HYPRSHELLD_EMAILD_DBUS_RUN_SESSION}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        -- "$<TARGET_FILE:${mailbox_target}>")
    set_tests_properties(emaild-mailbox-${kind} PROPERTIES TIMEOUT 45 LABELS "email;dbus")
endforeach()
add_test(NAME emaild-authorization COMMAND
    "${HYPRSHELLD_EMAILD_DBUS_RUN_SESSION}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-emaild-authorization-test>")
set_tests_properties(emaild-authorization PROPERTIES TIMEOUT 45
    LABELS "email;dbus")

qt_add_executable(hyprshelld-confirmation-event-test confirmation_event_test.cpp)
target_link_libraries(hyprshelld-confirmation-event-test PRIVATE hyprshelld-email-client Qt6::Test)
add_test(NAME confirmation-event COMMAND hyprshelld-confirmation-event-test)
set_tests_properties(confirmation-event PROPERTIES TIMEOUT 30 LABELS email)

foreach(kind IN ITEMS export pdf calendar)
    qt_add_executable(hyprshelld-email-attachment-${kind}-test attachment_${kind}_test.cpp)
    target_include_directories(hyprshelld-email-attachment-${kind}-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(hyprshelld-email-attachment-${kind}-test PRIVATE
        hyprshelld-email-client Qt6::Gui Qt6::Test)
    add_test(NAME email-attachment-${kind} COMMAND hyprshelld-email-attachment-${kind}-test)
    set_tests_properties(email-attachment-${kind} PROPERTIES TIMEOUT 30 LABELS email
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

qt_add_executable(hyprshelld-email-draft-message-test email_draft_message_test.cpp)
target_include_directories(hyprshelld-email-draft-message-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-email-draft-message-test PRIVATE hyprshelld-email-client Qt6::Test)
target_compile_definitions(hyprshelld-email-draft-message-test PRIVATE
    HYPRSHELLD_DRAFT_PYTHON="$<TARGET_FILE:Python3::Interpreter>"
    HYPRSHELLD_DRAFT_REOPEN="${CMAKE_CURRENT_SOURCE_DIR}/email_draft_reopen.py")
add_test(NAME email-draft-message COMMAND hyprshelld-email-draft-message-test)
set_tests_properties(email-draft-message PROPERTIES TIMEOUT 45 LABELS email)

qt_add_executable(hyprshelld-email-drafts-test email_drafts_test.cpp)
target_compile_definitions(hyprshelld-email-drafts-test PRIVATE
    HYPRSHELLD_DRAFT_IMPORTS="${QT_QML_OUTPUT_DIRECTORY}"
    HYPRSHELLD_DRAFT_VIEW="${PROJECT_SOURCE_DIR}/src/email/EmailView.qml")
target_link_libraries(hyprshelld-email-drafts-test PRIVATE
    hyprshelld-email-client hyprshelld-emaild-core hyprshelld-ui Qt6::Quick Qt6::Test)
add_test(NAME email-drafts COMMAND "${HYPRSHELLD_EMAILD_DBUS_RUN_SESSION}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-email-drafts-test>")
set_tests_properties(email-drafts PROPERTIES TIMEOUT 90 LABELS "email;dbus"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")

qt_add_executable(hyprshelld-email-reply-message-test email_reply_message_test.cpp)
target_include_directories(hyprshelld-email-reply-message-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-email-reply-message-test PRIVATE hyprshelld-email-client Qt6::Test)
add_test(NAME email-reply-message COMMAND hyprshelld-email-reply-message-test)
set_tests_properties(email-reply-message PROPERTIES TIMEOUT 30 LABELS email)

qt_add_executable(hyprshelld-email-mailto-link-test email_mailto_link_test.cpp)
target_include_directories(hyprshelld-email-mailto-link-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-email-mailto-link-test PRIVATE hyprshelld-email-client Qt6::Test)
add_test(NAME email-mailto-link COMMAND hyprshelld-email-mailto-link-test)
set_tests_properties(email-mailto-link PROPERTIES TIMEOUT 30 LABELS email)

qt_add_executable(hyprshelld-email-message-import-test email_message_import_test.cpp)
target_include_directories(hyprshelld-email-message-import-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-email-message-import-test PRIVATE hyprshelld-email-client Qt6::Test)
add_test(NAME email-message-import COMMAND hyprshelld-email-message-import-test)
set_tests_properties(email-message-import PROPERTIES TIMEOUT 45 LABELS email)

if(TARGET hyprshelld-mail-renderer)
    find_package(Qt6QuickTest REQUIRED)
    qt_add_executable(hyprshelld-email-renderer-test email_renderer_test.cpp)
    target_include_directories(hyprshelld-email-renderer-test PRIVATE "${PROJECT_SOURCE_DIR}/src/email")
    target_link_libraries(hyprshelld-email-renderer-test PRIVATE
        hyprshelld-mail-renderer hyprshelld-ui Qt6::QuickTest Qt6::Network)
    qt_add_resources(hyprshelld-email-renderer-test mail_test_document PREFIX "/mail"
        BASE "${PROJECT_SOURCE_DIR}/src/email" FILES "${PROJECT_SOURCE_DIR}/src/email/MailDocument.qml")
    add_test(NAME email-renderer COMMAND hyprshelld-email-renderer-test
        -input "${CMAKE_CURRENT_SOURCE_DIR}/visual/tst_email_html.qml" -import "${QT_QML_OUTPUT_DIRECTORY}")
    set_tests_properties(email-renderer PROPERTIES TIMEOUT 75 LABELS email SKIP_RETURN_CODE 77
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")
endif()
