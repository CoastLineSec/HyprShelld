qt_add_executable(hyprshelld-emaild-storage-test emaild_storage_test.cpp)
target_include_directories(hyprshelld-emaild-storage-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-emaild-storage-test PRIVATE
    hyprshelld-emaild-core Qt6::Test SQLite3::SQLite3)
add_test(NAME emaild-storage COMMAND hyprshelld-emaild-storage-test)
set_tests_properties(emaild-storage PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-emaild-authorization-test
    emaild_authorization_test.cpp)
target_include_directories(hyprshelld-emaild-authorization-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-emaild-authorization-test PRIVATE
    hyprshelld-emaild-core Qt6::DBus Qt6::Test)
find_program(HYPRSHELLD_EMAILD_DBUS_RUN_SESSION NAMES dbus-run-session REQUIRED)
add_test(NAME emaild-authorization COMMAND
    "${HYPRSHELLD_EMAILD_DBUS_RUN_SESSION}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-emaild-authorization-test>")
set_tests_properties(emaild-authorization PROPERTIES TIMEOUT 45
    LABELS "email;dbus")
