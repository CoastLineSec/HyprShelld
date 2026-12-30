qt_add_library(hyprshelld-contacts-store STATIC contact_store.cpp contact_store.h contact_sql.h online_books.cpp)
target_include_directories(hyprshelld-contacts-store PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-contacts-store PUBLIC Qt6::Core PRIVATE SQLite3::SQLite3 Qt6::Gui hyprshelld-vcard)

qt_add_executable(hyprshelld-contactsd main.cpp)
target_compile_definitions(hyprshelld-contactsd PRIVATE
    HYPRSHELLD_ACCOUNTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-accountsd"
    HYPRSHELLD_EMAIL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-email"
    HYPRSHELLD_CONTACTS_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-contacts")
target_link_libraries(hyprshelld-contactsd PRIVATE
    hyprshelld-contacts-store hyprshelld-application-gate hyprshelld-sync-conditions Qt6::Concurrent)
install(TARGETS hyprshelld-contactsd RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
