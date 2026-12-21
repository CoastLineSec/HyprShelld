pkg_check_modules(Secret REQUIRED IMPORTED_TARGET GLOBAL libsecret-1>=0.21)
pkg_check_modules(ACCOUNTS_EDS REQUIRED IMPORTED_TARGET GLOBAL libecal-2.0>=3.50 libedataserver-1.2>=3.50)
pkg_check_modules(ACCOUNTS_CAMEL REQUIRED IMPORTED_TARGET GLOBAL camel-1.2>=3.50)
find_package(OpenSSL 3.0 REQUIRED GLOBAL COMPONENTS Crypto)
set(HYPRSHELLD_GOOGLE_CLIENT_ID "" CACHE STRING "Project-owned Google Desktop application client ID")
set(HYPRSHELLD_GOOGLE_CLIENT_SECRET "" CACHE STRING "Google Desktop client secret (public client metadata, not confidential)")
if(NOT HYPRSHELLD_GOOGLE_CLIENT_ID STREQUAL "" AND
   NOT HYPRSHELLD_GOOGLE_CLIENT_ID MATCHES "^[A-Za-z0-9_-]+\\.apps\\.googleusercontent\\.com$")
    message(FATAL_ERROR "HYPRSHELLD_GOOGLE_CLIENT_ID must identify a Google Desktop application")
endif()
string(LENGTH "${HYPRSHELLD_GOOGLE_CLIENT_ID}" google_client_id_length)
string(LENGTH "${HYPRSHELLD_GOOGLE_CLIENT_SECRET}" google_client_secret_length)
if(google_client_id_length GREATER 247 OR google_client_secret_length GREATER 512 OR
   (NOT HYPRSHELLD_GOOGLE_CLIENT_SECRET STREQUAL "" AND
    NOT HYPRSHELLD_GOOGLE_CLIENT_SECRET MATCHES "^[A-Za-z0-9_-]+$"))
    message(FATAL_ERROR "Invalid Google Desktop client registration metadata")
endif()
configure_file(google_registration.h.in google_registration.h @ONLY)
set(HYPRSHELLD_MICROSOFT_CLIENT_ID "" CACHE STRING "Project-owned Microsoft native client ID for personal and work/school accounts")
set(microsoft_uuid_group "[0-9a-f][0-9a-f][0-9a-f][0-9a-f]")
set(microsoft_uuid_pattern "^${microsoft_uuid_group}${microsoft_uuid_group}-${microsoft_uuid_group}-${microsoft_uuid_group}-${microsoft_uuid_group}-${microsoft_uuid_group}${microsoft_uuid_group}${microsoft_uuid_group}$")
if(NOT HYPRSHELLD_MICROSOFT_CLIENT_ID STREQUAL "" AND
   (NOT HYPRSHELLD_MICROSOFT_CLIENT_ID MATCHES "${microsoft_uuid_pattern}" OR
    HYPRSHELLD_MICROSOFT_CLIENT_ID STREQUAL "00000000-0000-0000-0000-000000000000"))
    message(FATAL_ERROR "HYPRSHELLD_MICROSOFT_CLIENT_ID must be a canonical nonzero application UUID")
endif()
configure_file(microsoft_registration.h.in microsoft_registration.h @ONLY)
set(HYPRSHELLD_FASTMAIL_CLIENT_ID "" CACHE STRING "Project-owned Fastmail native OAuth client ID")
string(LENGTH "${HYPRSHELLD_FASTMAIL_CLIENT_ID}" fastmail_client_id_length)
if(fastmail_client_id_length GREATER 256 OR
   (NOT HYPRSHELLD_FASTMAIL_CLIENT_ID STREQUAL "" AND
    NOT HYPRSHELLD_FASTMAIL_CLIENT_ID MATCHES "^[!-~]+$"))
    message(FATAL_ERROR "HYPRSHELLD_FASTMAIL_CLIENT_ID must be bounded printable public registration metadata")
endif()
string(REPLACE "\\" "\\\\" fastmail_client_id_escaped "${HYPRSHELLD_FASTMAIL_CLIENT_ID}")
string(REPLACE "\"" "\\\"" fastmail_client_id_escaped "${fastmail_client_id_escaped}")
configure_file(fastmail_registration.h.in fastmail_registration.h @ONLY)
set(HYPRSHELLD_DROPBOX_CLIENT_ID "" CACHE STRING "Project-owned Dropbox native OAuth app key")
set(HYPRSHELLD_DROPBOX_REDIRECT_PORT "53682" CACHE STRING
    "Fixed 127.0.0.1 port registered for the Dropbox OAuth redirect")
string(LENGTH "${HYPRSHELLD_DROPBOX_CLIENT_ID}" dropbox_client_id_length)
if(dropbox_client_id_length GREATER 256 OR
   (NOT HYPRSHELLD_DROPBOX_CLIENT_ID STREQUAL "" AND
    NOT HYPRSHELLD_DROPBOX_CLIENT_ID MATCHES "^[!-~]+$"))
    message(FATAL_ERROR "HYPRSHELLD_DROPBOX_CLIENT_ID must be bounded printable public registration metadata")
endif()
if(NOT HYPRSHELLD_DROPBOX_REDIRECT_PORT MATCHES "^[1-9][0-9]*$" OR
   HYPRSHELLD_DROPBOX_REDIRECT_PORT LESS 1024 OR
   HYPRSHELLD_DROPBOX_REDIRECT_PORT GREATER 65535)
    message(FATAL_ERROR "HYPRSHELLD_DROPBOX_REDIRECT_PORT must be an unprivileged TCP port from 1024 through 65535")
endif()
string(REPLACE "\\" "\\\\" dropbox_client_id_escaped "${HYPRSHELLD_DROPBOX_CLIENT_ID}")
string(REPLACE "\"" "\\\"" dropbox_client_id_escaped "${dropbox_client_id_escaped}")
configure_file(dropbox_registration.h.in dropbox_registration.h @ONLY)
add_subdirectory("${PROJECT_SOURCE_DIR}/third_party/jwt-cpp" "${CMAKE_CURRENT_BINARY_DIR}/jwt-cpp")
qt_add_library(hyprshelld-note-mime STATIC fastmail_note_mime.cpp fastmail_note_mime.h)
target_link_libraries(hyprshelld-note-mime PRIVATE Qt6::Core PkgConfig::ACCOUNTS_CAMEL LibXml2::LibXml2)

qt_add_library(hyprshelld-accounts-core STATIC
    account_store.cpp account_store.h credential_vault.cpp credential_vault.h
    drive_accounts.cpp drive_accounts.h
    note_accounts.cpp note_accounts.h
    nextcloud_notes_provider.cpp nextcloud_notes_provider.h
    fastmail_notes_provider.cpp fastmail_notes_provider.h
    contact_accounts.cpp contact_accounts.h contact_accounts_service.cpp contact_accounts_service.h
    carddav_provider.cpp carddav_provider.h jmap_contacts.cpp jmap_contacts.h
    google_contacts.cpp google_contacts.h microsoft_contacts.cpp microsoft_contacts.h
    nextcloud_provider.cpp nextcloud_provider.h accounts_service.cpp accounts_service.h
    google_crypto.cpp google_crypto.h google_provider.cpp google_provider.h
    google_callback.cpp google_callback.h oauth_crypto.cpp oauth_crypto.h oauth_provider_utils.h
    microsoft_crypto.cpp microsoft_crypto.h microsoft_provider.cpp microsoft_provider.h
    fastmail_provider.cpp fastmail_provider.h
    dropbox_provider.cpp dropbox_provider.h
    caldav_types.cpp caldav_types.h caldav_provider.cpp caldav_provider.h
    mail_types.cpp mail_types.h mail_probe.cpp mail_probe.h
    webdav_types.cpp webdav_types.h webdav_provider.cpp webdav_provider.h
    proton_bridge_companion.cpp proton_bridge_companion.h
    proton_drive_companion.cpp proton_drive_companion.h
    icloud_drive_adapter.cpp icloud_drive_adapter.h
    calendar_bridge.cpp calendar_bridge.h
    email_consumer_bridge.cpp email_consumer_bridge.h
    email_credential_lease_server.cpp email_credential_lease_server.h)
target_compile_definitions(hyprshelld-accounts-core PRIVATE
    HYPRSHELLD_FILES_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-files"
    HYPRSHELLD_FILESD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-filesd"
    HYPRSHELLD_NOTEPADD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-notepadd"
    HYPRSHELLD_SETTINGS_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-settings"
    HYPRSHELLD_CONTACTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contactsd")
set_target_properties(hyprshelld-accounts-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-accounts-core PUBLIC "${PROJECT_SOURCE_DIR}/src" PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-accounts-core PUBLIC Qt6::Core Qt6::DBus Qt6::Network
    hyprshelld-component-core PRIVATE hyprshelld-vcard hyprshelld-application-gate PkgConfig::Secret PkgConfig::ACCOUNTS_EDS
    hyprshelld-note-mime PkgConfig::ACCOUNTS_CAMEL LibXml2::LibXml2 PkgConfig::Systemd OpenSSL::Crypto hyprshelld-jwt-cpp)
qt_add_dbus_adaptor(accounts_adaptor_sources
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Accounts1.xml"
    accounts_service.h HyprShelld::AccountsService accounts1_adaptor Accounts1Adaptor)
qt_add_executable(hyprshelld-accountsd main.cpp ${accounts_adaptor_sources})
target_include_directories(hyprshelld-accountsd PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(hyprshelld-accountsd PRIVATE
    HYPRSHELLD_EMAILD_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-emaild")
target_link_libraries(hyprshelld-accountsd PRIVATE hyprshelld-accounts-core)
install(TARGETS hyprshelld-accountsd RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES "${PROJECT_SOURCE_DIR}/third_party/jwt-cpp/LICENSE"
    "${PROJECT_SOURCE_DIR}/third_party/jwt-cpp/LICENSE.picojson"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/hyprshelld/jwt-cpp")
