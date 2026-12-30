qt_add_executable(
    hyprshelld-toolchain-test
    qt_toolchain_test.cpp
)

qt_add_executable(hyprshelld-color-config-test color_config_test.cpp)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(HYPRSHELLD_TEST_OPENSSL NAMES openssl REQUIRED)
find_program(HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE NAMES dbus-run-session REQUIRED)

option(HYPRSHELLD_BUILD_WORKER_QUALIFICATION "Build the isolated worker fixtures for disposable-session tests" OFF)
if(HYPRSHELLD_BUILD_WORKER_QUALIFICATION)
    add_subdirectory(worker-sandbox)
    add_test(NAME worker-controller COMMAND "${Python3_EXECUTABLE}" -B
        "${CMAKE_CURRENT_SOURCE_DIR}/worker-sandbox/test_worker_controller.py")
endif()

qt_add_executable(hyprshelld-note-accounts-test note_accounts_test.cpp)
target_link_libraries(hyprshelld-note-accounts-test PRIVATE hyprshelld-accounts-core Qt6::Test)
add_test(NAME note-accounts COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-note-accounts-test>")
set_tests_properties(note-accounts PROPERTIES TIMEOUT 30 ENVIRONMENT "HYPRSHELLD_NOTES_PRIVATE_BUS=1")

foreach(accounts_test IN ITEMS account_store accounts_provider nextcloud_notes_provider fastmail_note_mime fastmail_notes_provider accounts_service google_crypto google_callback google_provider microsoft_crypto microsoft_provider fastmail_provider dropbox_provider caldav_provider mail_probe webdav_provider proton_bridge_companion proton_drive_companion icloud_drive_adapter)
    string(REPLACE "_" "-" accounts_test_name "${accounts_test}")
    qt_add_executable(hyprshelld-${accounts_test_name}-test ${accounts_test}_test.cpp)
    target_link_libraries(hyprshelld-${accounts_test_name}-test PRIVATE hyprshelld-accounts-core Qt6::Test)
    add_test(NAME ${accounts_test_name} COMMAND hyprshelld-${accounts_test_name}-test)
    set_tests_properties(${accounts_test_name} PROPERTIES TIMEOUT 30)
endforeach()
target_link_libraries(hyprshelld-fastmail-notes-provider-test PRIVATE hyprshelld-notepadd-core)
qt_add_executable(hyprshelld-email-credential-lease-test
    email_credential_lease_test.cpp
    ../src/emaild/email_credential_lease_client.cpp
    ../src/emaild/email_credential_lease_client.h)
target_include_directories(hyprshelld-email-credential-lease-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/src/emaild")
target_link_libraries(hyprshelld-email-credential-lease-test PRIVATE
    hyprshelld-accounts-core Qt6::Network Qt6::Test PkgConfig::Systemd)
add_test(NAME email-credential-lease COMMAND hyprshelld-email-credential-lease-test)
set_tests_properties(email-credential-lease PROPERTIES TIMEOUT 30)
qt_add_executable(hyprshelld-email-consumer-bridge-activation-test
    email_consumer_bridge_activation_test.cpp)
target_link_libraries(hyprshelld-email-consumer-bridge-activation-test PRIVATE
    hyprshelld-accounts-core Qt6::DBus Qt6::Test)
find_program(HYPRSHELLD_EMAIL_CONSUMER_DBUS_RUN_SESSION
    NAMES dbus-run-session REQUIRED)
set(HYPRSHELLD_EMAIL_CONSUMER_BRIDGE_ACTIVATION_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/email-consumer-bridge-activation-services")
file(MAKE_DIRECTORY "${HYPRSHELLD_EMAIL_CONSUMER_BRIDGE_ACTIVATION_DIRECTORY}")
file(GENERATE OUTPUT
    "${HYPRSHELLD_EMAIL_CONSUMER_BRIDGE_ACTIVATION_DIRECTORY}/org.hyprshelld.Email1.service"
    CONTENT "[D-BUS Service]\nName=org.hyprshelld.Email1\nExec=$<TARGET_FILE:hyprshelld-email-consumer-bridge-activation-test> --engine-endpoint\n")
configure_file(email_consumer_bridge_activation_session.conf.in
    "${CMAKE_CURRENT_BINARY_DIR}/email_consumer_bridge_activation_session.conf" @ONLY)
add_test(NAME email-consumer-bridge-activation COMMAND
    "${HYPRSHELLD_EMAIL_CONSUMER_DBUS_RUN_SESSION}"
    "--config-file=${CMAKE_CURRENT_BINARY_DIR}/email_consumer_bridge_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-email-consumer-bridge-activation-test>")
set_tests_properties(email-consumer-bridge-activation PROPERTIES TIMEOUT 35
    ENVIRONMENT "HYPRSHELLD_EMAIL_CONSUMER_ACTIVATION=success")
add_test(NAME email-consumer-bridge-activation-failure COMMAND
    "${HYPRSHELLD_EMAIL_CONSUMER_DBUS_RUN_SESSION}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-email-consumer-bridge-activation-test>")
set_tests_properties(email-consumer-bridge-activation-failure PROPERTIES TIMEOUT 15
    ENVIRONMENT "HYPRSHELLD_EMAIL_CONSUMER_ACTIVATION=failure")
set_tests_properties(accounts-service PROPERTIES TIMEOUT 90)
target_link_options(hyprshelld-account-store-test PRIVATE "-Wl,--wrap=fsync")
target_link_options(hyprshelld-accounts-service-test PRIVATE "-Wl,--wrap=fsync")
target_link_libraries(hyprshelld-google-crypto-test PRIVATE hyprshelld-jwt-cpp)
target_link_libraries(hyprshelld-google-provider-test PRIVATE hyprshelld-jwt-cpp)
target_link_libraries(hyprshelld-microsoft-crypto-test PRIVATE hyprshelld-jwt-cpp)
target_link_libraries(hyprshelld-microsoft-provider-test PRIVATE hyprshelld-jwt-cpp)
target_link_libraries(hyprshelld-mail-probe-test PRIVATE PkgConfig::ACCOUNTS_CAMEL)
target_compile_definitions(hyprshelld-mail-probe-test PRIVATE
    HYPRSHELLD_TEST_PYTHON="${Python3_EXECUTABLE}"
    HYPRSHELLD_TEST_OPENSSL="${HYPRSHELLD_TEST_OPENSSL}"
    HYPRSHELLD_MAIL_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/online-accounts/mail_server.py")
pkg_check_modules(WaylandServer REQUIRED IMPORTED_TARGET wayland-server)
set(lock_client_dir "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client")
set(lock_protocol "${lock_client_dir}/protocols/hyprland-lock-notify-v1.xml")
set(lock_server_header "${CMAKE_CURRENT_BINARY_DIR}/hyprland-lock-notify-v1-server.h")
add_custom_command(
    OUTPUT "${lock_server_header}"
    COMMAND "${WAYLAND_SCANNER_EXECUTABLE}" server-header "${lock_protocol}" "${lock_server_header}"
    DEPENDS "${lock_protocol}"
    VERBATIM
)
qt_add_executable(hyprshelld-session-lock-state-test
    session_lock_state_test.cpp "${lock_server_header}"
    "${lock_client_dir}/session_lock_state.cpp" "${lock_client_dir}/session_lock_state.h"
    "${lock_client_dir}/sleep_transition.cpp" "${lock_client_dir}/sleep_transition.h")
target_include_directories(hyprshelld-session-lock-state-test PRIVATE
    "${lock_client_dir}" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-session-lock-state-test PRIVATE
    hyprshelld-lock-notify-protocol hyprshelld-lock-runtime Qt6::Gui Qt6::Qml Qt6::Test Qt6::WaylandClient PkgConfig::WaylandServer)
add_test(NAME session-lock-state COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" -- "$<TARGET_FILE:hyprshelld-session-lock-state-test>")
set_tests_properties(session-lock-state PROPERTIES TIMEOUT 15)

qt_add_executable(hyprshelld-lock-hint-test lock_hint_test.cpp "${lock_server_header}")
target_include_directories(hyprshelld-lock-hint-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-lock-hint-test PRIVATE
    hyprshelld-lock-notify-protocol Qt6::Test Qt6::DBus PkgConfig::WaylandServer)
target_compile_definitions(hyprshelld-lock-hint-test PRIVATE
    LOCK_HINT_EXECUTABLE="$<TARGET_FILE:hyprshelld-lock-hint>")
add_dependencies(hyprshelld-lock-hint-test hyprshelld-lock-hint)
add_test(NAME lock-hint COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" -- "$<TARGET_FILE:hyprshelld-lock-hint-test>")
set_tests_properties(lock-hint PROPERTIES TIMEOUT 25)


qt_add_executable(hyprshelld-calendar-app-handoff-test calendar_app_handoff_test.cpp)
target_link_libraries(hyprshelld-calendar-app-handoff-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME calendar-app-handoff COMMAND hyprshelld-calendar-app-handoff-test)
set_tests_properties(calendar-app-handoff PROPERTIES TIMEOUT 20)

qt_add_executable(hyprshelld-bar-agenda-reader-test bar_agenda_reader_test.cpp)
target_link_libraries(hyprshelld-bar-agenda-reader-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME bar-agenda-reader COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-bar-agenda-reader-test>")
set_tests_properties(bar-agenda-reader PROPERTIES TIMEOUT 20)

qt_add_executable(hyprshelld-lock-presentation-test lock_presentation_test.cpp)
pkg_check_modules(Fontconfig REQUIRED IMPORTED_TARGET fontconfig)
qt_add_executable(hyprshelld-appearance-identity-test
    appearance_identity_test.cpp
    ../src/qml/HyprShelld/UI/appearance_identity.cpp
    ../src/qml/HyprShelld/UI/appearance_identity.h
    ../src/qml/HyprShelld/Client/launcher_models.cpp
    ../src/qml/HyprShelld/Client/launcher_models.h
    ../src/qml/HyprShelld/Client/search_result_model.cpp
    ../src/qml/HyprShelld/Client/search_result_model.h)
target_include_directories(hyprshelld-appearance-identity-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/UI"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client")
target_link_libraries(hyprshelld-appearance-identity-test PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Test PkgConfig::Fontconfig)
add_test(NAME appearance-identity COMMAND hyprshelld-appearance-identity-test)
set_tests_properties(appearance-identity PROPERTIES TIMEOUT 30
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FATAL_WARNINGS=1")
target_link_libraries(hyprshelld-lock-presentation-test PRIVATE hyprshelld-lock-presentation Qt6::Test)
add_test(NAME lock-presentation COMMAND hyprshelld-lock-presentation-test)
qt_add_executable(hyprshelld-lock-controls-test lock_controls_test.cpp)
target_link_libraries(hyprshelld-lock-controls-test PRIVATE hyprshelld-lock-controls Qt6::Test)
add_test(NAME lock-controls COMMAND hyprshelld-lock-controls-test)
qt_add_executable(hyprshelld-lock-process-test lock_process_test.cpp)
target_link_libraries(hyprshelld-lock-process-test PRIVATE hyprshelld-lock-process Qt6::Test)
add_test(NAME lock-process COMMAND hyprshelld-lock-process-test)
set_tests_properties(lock-process PROPERTIES TIMEOUT 40)
qt_add_executable(hyprshelld-login-startup-reporter-test
    login_startup_reporter_test.cpp
    ../src/qml/HyprShelld/Client/login_startup_reporter.cpp
    ../src/qml/HyprShelld/Client/login_startup_reporter.h)
target_include_directories(hyprshelld-login-startup-reporter-test PRIVATE
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client")
target_link_libraries(hyprshelld-login-startup-reporter-test PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
add_test(NAME login-startup-reporter COMMAND hyprshelld-login-startup-reporter-test)
set_tests_properties(login-startup-reporter PROPERTIES TIMEOUT 30
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
target_link_libraries(hyprshelld-color-config-test PRIVATE hyprshelld-configd-core Qt6::Test)
add_test(NAME color-config COMMAND hyprshelld-color-config-test)

qt_add_executable(hyprshelld-color-core-test color_core_test.cpp)
target_link_libraries(hyprshelld-color-core-test PRIVATE hyprshelld-color-core Qt6::Test)
add_test(NAME color-core COMMAND hyprshelld-color-core-test)

qt_add_executable(hyprshelld-colors-cli-test colors_cli_test.cpp)
target_link_libraries(hyprshelld-colors-cli-test PRIVATE hyprshelld-color-core Qt6::Test)
target_compile_definitions(hyprshelld-colors-cli-test PRIVATE
    HYPRSHELLD_COLORS_EXECUTABLE="$<TARGET_FILE:hyprshelld-colors>")
add_dependencies(hyprshelld-colors-cli-test hyprshelld-colors)
add_test(NAME colors-cli COMMAND hyprshelld-colors-cli-test)
set_tests_properties(colors-cli PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-screen-capture-test screen_capture_test.cpp)
target_include_directories(hyprshelld-screen-capture-test PRIVATE "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/UI")
target_link_libraries(hyprshelld-screen-capture-test PRIVATE hyprshelld-ui PkgConfig::PipeWire Qt6::Test)
add_test(NAME screen-capture COMMAND hyprshelld-screen-capture-test)
set_tests_properties(screen-capture PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-color-picker-test color_picker_test.cpp)
foreach(time_test IN ITEMS formatter clock)
    qt_add_executable(hyprshelld-time-${time_test}-test time_${time_test}_test.cpp)
    target_link_libraries(hyprshelld-time-${time_test}-test PRIVATE hyprshelld-ui Qt6::Test)
    target_include_directories(hyprshelld-time-${time_test}-test PRIVATE "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/UI" "${PROJECT_SOURCE_DIR}/src")
    add_test(NAME time-${time_test} COMMAND hyprshelld-time-${time_test}-test)
    set_tests_properties(time-${time_test} PROPERTIES TIMEOUT 15 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
target_link_libraries(hyprshelld-color-picker-test PRIVATE hyprshelld-ui hyprshelld-client Qt6::Test)
target_include_directories(hyprshelld-color-picker-test PRIVATE "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/UI" "${PROJECT_SOURCE_DIR}/src")
add_test(NAME color-picker COMMAND hyprshelld-color-picker-test)
set_tests_properties(color-picker PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)

qt_add_executable(hyprshelld-color-service-test color_service_test.cpp)
target_link_libraries(hyprshelld-color-service-test PRIVATE hyprshelld-colord-core Qt6::Gui Qt6::Test)
target_compile_definitions(hyprshelld-color-service-test PRIVATE WALLPAPER_IMAGE_HELPER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_dependencies(hyprshelld-color-service-test hyprshelld-wallpaper-image)
add_test(NAME color-service COMMAND hyprshelld-color-service-test)
set_tests_properties(color-service PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-wallpaper-image-test wallpaper_image_test.cpp)
target_link_libraries(hyprshelld-wallpaper-image-test PRIVATE Qt6::Core Qt6::Gui Qt6::Test hyprshelld-wallpaper-media)
target_compile_definitions(hyprshelld-wallpaper-image-test PRIVATE
    WALLPAPER_IMAGE_HELPER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_dependencies(hyprshelld-wallpaper-image-test hyprshelld-wallpaper-image)
add_test(NAME wallpaper-image COMMAND hyprshelld-wallpaper-image-test)
set_tests_properties(wallpaper-image PROPERTIES TIMEOUT 60)

add_executable(hyprshelld-wallpaper-library-test wallpaper_library_test.cpp)
target_link_libraries(hyprshelld-wallpaper-library-test PRIVATE hyprshelld-client Qt6::Test)
target_include_directories(hyprshelld-wallpaper-library-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(hyprshelld-wallpaper-library-test PRIVATE
    WALLPAPER_IMAGE_HELPER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_dependencies(hyprshelld-wallpaper-library-test hyprshelld-wallpaper-image)
add_test(NAME wallpaper-library COMMAND hyprshelld-wallpaper-library-test)
set_tests_properties(wallpaper-library PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-wallpaper-rotation-test wallpaper_rotation_test.cpp)
target_link_libraries(hyprshelld-wallpaper-rotation-test PRIVATE hyprshelld-wallpaper-media Qt6::Gui Qt6::Test)
target_compile_definitions(hyprshelld-wallpaper-rotation-test PRIVATE
    WALLPAPER_IMAGE_HELPER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_dependencies(hyprshelld-wallpaper-rotation-test hyprshelld-wallpaper-image)
add_test(NAME wallpaper-rotation COMMAND hyprshelld-wallpaper-rotation-test)
set_tests_properties(wallpaper-rotation PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-hyprpaper-client-test tst_hyprpaper_client.cpp)
target_link_libraries(hyprshelld-hyprpaper-client-test PRIVATE
    hyprshelld-wallpaper-ipc hyprshelld-wallpaper-test-protocol Qt6::Test)
target_compile_definitions(hyprshelld-hyprpaper-client-test PRIVATE
    WALLPAPER_IPC_WORKER="$<TARGET_FILE:hyprshelld-wallpaper-ipc-worker>")
add_test(NAME hyprpaper-client COMMAND hyprshelld-hyprpaper-client-test)
set_tests_properties(hyprpaper-client PROPERTIES TIMEOUT 35)

target_link_libraries(
    hyprshelld-toolchain-test
    PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME toolchain
    COMMAND hyprshelld-toolchain-test
)

add_test(
    NAME quickshell-version
    COMMAND "${QUICKSHELL_EXECUTABLE}" --version
)

set_tests_properties(
    quickshell-version
    PROPERTIES
        PASS_REGULAR_EXPRESSION
            "^Quickshell 0\\.3\\.2 \\(revision .*, distributed by [^)]+\\)"
)

# Check the Qt patch level even for local rebuilds of the Arch package.
add_test(
    NAME quickshell-qt-compatibility
    COMMAND "${QUICKSHELL_EXECUTABLE}" --private-check-compat
)

set(
    HYPRSHELLD_SCRIPT_MODEL_TEST_ROOT
    "${PROJECT_BINARY_DIR}/.qsm"
)
foreach(directory config state cache data runtime)
    file(
        MAKE_DIRECTORY
        "${HYPRSHELLD_SCRIPT_MODEL_TEST_ROOT}/${directory}"
    )
endforeach()
file(
    CHMOD
    "${HYPRSHELLD_SCRIPT_MODEL_TEST_ROOT}/runtime"
    PERMISSIONS
        OWNER_READ
        OWNER_WRITE
        OWNER_EXECUTE
)

add_test(
    NAME quickshell-script-model
    COMMAND
        "${CMAKE_COMMAND}"
        "-DQUICKSHELL_EXECUTABLE=${QUICKSHELL_EXECUTABLE}"
        "-DQML_IMPORT_PATH=${QT_QML_OUTPUT_DIRECTORY}"
        "-DTEST_BUILD_ROOT=${PROJECT_BINARY_DIR}"
        "-DTEST_ROOT=${HYPRSHELLD_SCRIPT_MODEL_TEST_ROOT}"
        "-DTEST_QML=${CMAKE_CURRENT_SOURCE_DIR}/quickshell/scriptmodel/shell.qml"
        -P
        "${CMAKE_CURRENT_SOURCE_DIR}/run_quickshell_script_model.cmake"
)

set_tests_properties(
    quickshell-script-model
    PROPERTIES
        PASS_REGULAR_EXPRESSION "SCRIPT_MODEL_RECONCILIATION_PASS"
        FAIL_REGULAR_EXPRESSION "SCRIPT_MODEL_RECONCILIATION_FAIL"
        TIMEOUT 15
        RUN_SERIAL TRUE
)

set(
    HYPRSHELLD_COMPONENT_HOSTS_TEST_ROOT
    "${PROJECT_BINARY_DIR}/.qch"
)

add_test(
    NAME quickshell-component-hosts
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
        "${CMAKE_COMMAND}"
        "-DQUICKSHELL_EXECUTABLE=${QUICKSHELL_EXECUTABLE}"
        "-DQML_IMPORT_PATH=${QT_QML_OUTPUT_DIRECTORY}"
        "-DSHARED_UI_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/UI"
        "-DBARD_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/bard"
        "-DTEST_BUILD_ROOT=${PROJECT_BINARY_DIR}"
        "-DTEST_ROOT=${HYPRSHELLD_COMPONENT_HOSTS_TEST_ROOT}"
        "-DTEST_QML=${CMAKE_CURRENT_SOURCE_DIR}/quickshell/component-hosts/shell.qml"
        -P
        "${CMAKE_CURRENT_SOURCE_DIR}/run_quickshell_component_hosts.cmake"
)

set_tests_properties(
    quickshell-component-hosts
    PROPERTIES
        PASS_REGULAR_EXPRESSION "COMPONENT_HOSTS_PASS"
        FAIL_REGULAR_EXPRESSION "COMPONENT_HOSTS_FAIL"
        TIMEOUT 15
        RUN_SERIAL TRUE
)

set(
    HYPRSHELLD_HYPRLAND_SOURCE_TEST_ROOT
    "${PROJECT_BINARY_DIR}/.hws"
)

add_test(
    NAME quickshell-hyprland-source
    COMMAND
        "${CMAKE_COMMAND}"
        "-DQUICKSHELL_EXECUTABLE=${QUICKSHELL_EXECUTABLE}"
        "-DQML_IMPORT_PATH=${QT_QML_OUTPUT_DIRECTORY}"
        "-DBARD_SOURCE_DIR=${PROJECT_SOURCE_DIR}/src/bard"
        "-DTEST_BUILD_ROOT=${PROJECT_BINARY_DIR}"
        "-DTEST_ROOT=${HYPRSHELLD_HYPRLAND_SOURCE_TEST_ROOT}"
        "-DTEST_QML=${CMAKE_CURRENT_SOURCE_DIR}/quickshell/hyprland-source-shell.qml"
        -P
        "${CMAKE_CURRENT_SOURCE_DIR}/run_quickshell_hyprland_source.cmake"
)

set_tests_properties(
    quickshell-hyprland-source
    PROPERTIES
        PASS_REGULAR_EXPRESSION "HYPRLAND_SOURCE_PASS"
        FAIL_REGULAR_EXPRESSION "HYPRLAND_SOURCE_FAIL"
        TIMEOUT 25
        RUN_SERIAL TRUE
)

add_test(
    NAME quickshell-launcher-ipc
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/quickshell_launcher_ipc_test.py"
        --quickshell "${QUICKSHELL_EXECUTABLE}"
        --bard-source "${PROJECT_SOURCE_DIR}/src/bard"
        --launcherd-source "${PROJECT_SOURCE_DIR}/src/launcherd"
)
set_tests_properties(quickshell-launcher-ipc PROPERTIES TIMEOUT 25)

set(
    HYPRSHELLD_QUALIFICATION_QML
    "${CMAKE_CURRENT_SOURCE_DIR}/quickshell/qualification/shell.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/quickshell/qualification/QualificationSurface.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/quickshell/qualification/QualificationBar.qml"
    "${CMAKE_CURRENT_SOURCE_DIR}/quickshell/qualification/QualificationPopout.qml"
)

add_test(
    NAME quickshell-qml-lint
    COMMAND
        "$<TARGET_FILE:Qt6::qmllint>"
        -W
        0
        ${HYPRSHELLD_QUALIFICATION_QML}
)

add_test(
    NAME shared-qml-lint
    COMMAND
        "$<TARGET_FILE:Qt6::qmllint>"
        -W
        0
        --bare
        -I
        "${QT_QML_OUTPUT_DIRECTORY}"
        -I
        "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PowerProfileSelector.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BrightnessControl.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothIcon.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MonitorMiniGraph.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/KeyboardLayoutButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/KeyboardLayoutPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ScratchPadButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ScratchPadPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PrivacyIndicatorButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PrivacyIndicatorStrip.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PrivacyIndicatorIcon.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PrivacyIndicatorPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WeatherButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WeatherPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WeatherFormat.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WeatherIcon.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/KeepAwakeButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/KeepAwakePanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NightLightButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NightLightPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SystemMonitorButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LogicalCpuGrid.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MemoryDetails.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/DriveHealth.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SensorReadouts.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TopApplications.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/StorageReadouts.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/GpuReadouts.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/VirtualMachineReadouts.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MonitorSectionHeader.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SystemMonitorPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PerformanceGraph.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ActiveWindowWidget.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ActiveWindowPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MediaSession.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MediaButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MediaArtwork.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MediaGlyph.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MediaPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothControls.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothPrivacy.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothDiscovery.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothPairingPrompt.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothPairedDevices.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothDeviceManager.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BluetoothPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PowerPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/Bar.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarWidgetRegion.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarWidgetFace.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarIconReadout.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarWidgetSlot.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/CalendarMonth.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarClockSummary.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarClockPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TimeWidget.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarCalendarMonth.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarCalendarAction.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarCalendarQuickEvent.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarWidgetPopout.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarSampleButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WidgetPopoutSample.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/DockGeometry.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/FrameGeometry.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/FrameOutline.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NotificationCard.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/FrameNotificationBanner.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NotificationActions.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NotificationButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SystemTrayWidget.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/VolumeIndicator.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SpeakerIcon.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/MicrophoneIcon.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarToolTip.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NetworkButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NetworkIcon.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NetworkPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/EnterpriseWifiForm.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NetworkTrafficChart.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NetworkTrafficPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NetworkSharingQuick.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WifiChooser.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/HiddenWifiForm.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SavedWifiNetworks.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/AudioButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/AudioPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/PlaybackMixer.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TrayArtwork.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TrayOrder.js"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TrayButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TrayActions.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/TrayPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/NotificationCenter.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/FrameOutlinePath.js"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/BarHeightControl.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherActionDrawer.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherApplicationGrid.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherApplicationTile.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherCategoryPicker.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherBusyIndicator.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherFilterFeedback.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/LauncherPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SearchBarPanel.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SearchResultList.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SearchResultRow.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SearchResultSection.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/SearchSourcePicker.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellTheme.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellPalette.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ControlMetrics.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ControlSurface.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ChoiceIndicator.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellSwitchIndicator.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellChoice.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellSwitch.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellSwitchDelegate.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellSlider.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellComboBox.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellTextField.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellCheckBox.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellRadioButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellSpinBox.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellTextArea.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellTabButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellToolButton.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellItemDelegate.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ShellDialog.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/ColorPicker.qml"
        "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/UI/WorkspaceSwitcher.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/Main.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AppearancePage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AppearancePreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarWidgetOrder.js"
        "${PROJECT_SOURCE_DIR}/src/settings/BarWidgetOrderCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarWidgetDialogFooter.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarWidgetSettingsDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarNetworkSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/PowerSettingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BluetoothSettingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AuthenticationPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ScreenSharingPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarNetworkWidgetDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/NetworkSharingPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/NetworkPerformancePage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarAudioSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarBluetoothSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarKeyboardLayoutSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarKeepAwakeSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarNightLightSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarActiveWindowSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarSystemMonitorSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarMediaSample.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/MonitorSectionEditor.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarDeviceWidgetDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarPrivacyWidgetDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarTimeWidgetDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarPreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BarSettingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DesktopLayoutSettingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/NotificationsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/FrameDimensionEditor.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DisplayOutputPicker.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/PlacementChoice.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DesktopEdgesPreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BindingEditor.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/BindingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/CompositorRecoveryDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ComponentPill.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ComponentReviewDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ComponentsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ColorsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DisplayAdoptionDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DisplaysPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DisplaySettingsCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/DisplayTopologyPreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/EnvironmentVariablesPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/GenericComponentSettings.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/GestureEditor.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/GestureSummaryList.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/InputPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/KeyboardLayouts.js"
        "${PROJECT_SOURCE_DIR}/src/settings/KeyboardLayoutPicker.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/KeyboardLayoutPreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/KeyboardLayoutsDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/InputDevicesPane.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/InputDeviceEditor.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/InputDeviceOverrideRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/InputDevicePreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/KeyboardProfilePicker.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/InputDevicesPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/HyprlandCatalogPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/HyprlandCategoryGraphic.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/HyprlandOptionRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/HyprlandOverviewPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/KeyboardShortcutsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/LauncherSettingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/LockLoginPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/LockLoginPreview.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/IdleLockingCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/LoginSettingsCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SharedTypographyCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/NightLightCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/OnlineAccountsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AccountProtonDialog.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AccountProviderIcon.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AccountProviderPicker.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AccountServiceCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/PermissionsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/RuleDecimalField.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/RuleOptionalField.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/RuleSafeIntegerField.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/RuleSummaryList.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/RulesPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SchemaSettingRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SearchdFilesystemSettings.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SearchdFilesystemStatusCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SettingsDecimalRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SettingsSelectRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SettingsSliderRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SettingsSpinBoxRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SettingsToggleRow.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AudioSettingsPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/FirewallPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/IncomingFirewallCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/NetworkIpPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/NetworkIpFamily.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/AudioSettingsDevices.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ShellHealthWarning.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ThemeAutomationCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ThemeModeSelector.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ControlStylePicker.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/HyprtoolkitCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/ApplicationThemesCard.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/WindowsLayoutPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/WorkspaceRuleEditor.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/WorkspaceRuleSummaryList.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/WorkspacesPage.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/WorkspaceSwitcherSettings.qml"
        "${PROJECT_SOURCE_DIR}/src/settings/SystemTraySettings.qml"
)

# The static checker needs two declarations missing from Quickshell 0.3.x.
# Use the installed type descriptions and scope each correction to its module.
function(add_quickshell_lint_metadata submodule typeinfo affected_types existing_declaration declaration)
    set(module_dir "Quickshell/${submodule}")
    set(source_dir "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}/${module_dir}")
    if(NOT EXISTS "${source_dir}/${typeinfo}.qmltypes")
        return()
    endif()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${source_dir}/qmldir" "${source_dir}/${typeinfo}.qmltypes")
    file(READ "${source_dir}/qmldir" qmldir)
    file(READ "${source_dir}/${typeinfo}.qmltypes" types)
    if(NOT types MATCHES "${affected_types}" OR qmldir MATCHES "${existing_declaration}")
        return()
    endif()

    set(import_root "${CMAKE_CURRENT_BINARY_DIR}/lint-imports/${typeinfo}")
    set(output_dir "${import_root}/${module_dir}")
    configure_file("${source_dir}/${typeinfo}.qmltypes" "${output_dir}/${typeinfo}.qmltypes" COPYONLY)
    file(CONFIGURE OUTPUT "${output_dir}/qmldir" CONTENT "${qmldir}\n${declaration}\n" @ONLY)
    set(quickshell_lint_import_args ${quickshell_lint_import_args} -I "${import_root}" PARENT_SCOPE)
endfunction()

if(Qt6_VERSION VERSION_GREATER_EQUAL "6.12.1")
    # Qt now resolves the umbrella module's version before following its re-exports.
    add_quickshell_lint_metadata("Hyprland" "quickshell-hyprland"
        "Module[ \t\r\n]*[{][ \t\r\n]*[}][ \t\r\n]*$" "(^|\n)export[ \t]" "export 0.0")
endif()
# GlobalShortcut's C++ base class PostReloadHook is described by the core module.
add_quickshell_lint_metadata("Hyprland/_GlobalShortcuts" "quickshell-hyprland-global-shortcuts"
    "prototype: \"PostReloadHook\"" "(^|\n)depends[ \t]+Quickshell([ \t\r\n]|$)" "depends Quickshell")

add_test(
    NAME surfaced-qml-lint
    COMMAND
        "$<TARGET_FILE:Qt6::qmllint>"
        -W
        0
        --bare
        -I
        "${QT_QML_OUTPUT_DIRECTORY}"
        ${quickshell_lint_import_args}
        -I
        "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
        "${PROJECT_SOURCE_DIR}/src/bard/shell.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/LauncherRequest.qml"
        "${PROJECT_SOURCE_DIR}/src/surfaced/shell.qml"
        "${PROJECT_SOURCE_DIR}/src/launcherd/shell.qml"
        "${PROJECT_SOURCE_DIR}/src/surfaced/ColorPickerSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/surfaced/AudioOsd.qml"
        "${PROJECT_SOURCE_DIR}/src/surfaced/WallpaperTransitionRouter.qml"
        "${PROJECT_SOURCE_DIR}/src/surfaced/WallpaperTransitionRouting.js"
        "${PROJECT_SOURCE_DIR}/src/surfaced/WallpaperTransitionSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/OverviewGrid.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/OverviewSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarRevealInput.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarRevealSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarRevealLease.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarStartupReveal.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarPopoutFocus.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/NotificationPlacement.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/NotificationCorner.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/BarPopoutSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/ConnectedFrame.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/FrameDockOutputs.qml"
        "${PROJECT_SOURCE_DIR}/src/dockd/shell.qml"
        "${PROJECT_SOURCE_DIR}/src/dockd/DockSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/dockd/DockAppButton.qml"
        "${PROJECT_SOURCE_DIR}/src/dockd/DockPinDragArea.qml"
        "${PROJECT_SOURCE_DIR}/src/dockd/DockPinMenu.qml"
        "${PROJECT_SOURCE_DIR}/src/dockd/DockRevealSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Dock/PanelWindowTracker.qml"
        "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Dock/PanelOverlap.js"
        "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Dock/DockApplications.qml"
        "${PROJECT_SOURCE_DIR}/src/launcherd/LauncherSurface.qml"
        "${PROJECT_SOURCE_DIR}/src/launcherd/LauncherSurfaceRouter.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/KeyboardLayoutSource.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/KeyboardLayoutProtocol.js"
        "${PROJECT_SOURCE_DIR}/src/bard/HyprlandWorkspaceSource.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/HyprlandSocketRequest.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/HyprlandEventStream.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/HyprlandWorkspaceProtocol.js"
        "${PROJECT_SOURCE_DIR}/src/bard/WorkspaceProjection.js"
        "${PROJECT_SOURCE_DIR}/src/bard/components/BarComponentHost.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/BuiltinComponentFactory.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/ComponentFactory.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/DeclarativeComponentFactory.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/LauncherButtonComponent.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/WorkspaceSwitcherComponent.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/ActiveWindowComponent.qml"
        "${PROJECT_SOURCE_DIR}/src/bard/components/TimeComponent.qml"
)

set(HYPRSHELLD_COORDINATOR_PROXY_SOURCES)

qt_add_dbus_interface(
    HYPRSHELLD_COORDINATOR_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Coordinator1.xml"
    coordinator1_interface
)

set(HYPRSHELLD_CONFIG_PROXY_SOURCES)

set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
    PROPERTIES
        INCLUDE "config/search_settings.h"
)

qt_add_dbus_interface(
    HYPRSHELLD_CONFIG_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
    config1_interface
)

set(HYPRSHELLD_COMPONENT_MANAGER_PROXY_SOURCES)
set(HYPRSHELLD_COMPONENT_CONFIG_PROXY_SOURCES)
set(HYPRSHELLD_COMPONENT_RUNTIME_PROXY_SOURCES)
set(HYPRSHELLD_COMPOSITOR_PROXY_SOURCES)

qt_add_dbus_interface(
    HYPRSHELLD_COMPONENT_MANAGER_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentManager1.xml"
    component_manager1_interface
)

qt_add_dbus_interface(
    HYPRSHELLD_COMPONENT_CONFIG_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentConfig1.xml"
    component_config1_interface
)

qt_add_dbus_interface(
    HYPRSHELLD_COMPONENT_RUNTIME_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentRuntime1.xml"
    component_runtime1_interface
)

qt_add_dbus_interface(
    HYPRSHELLD_COMPOSITOR_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor1.xml"
    compositor1_interface
)

set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor2.xml"
    PROPERTIES
        INCLUDE "compositord/compositor2_dbus_types.h"
)

qt_add_dbus_interface(
    HYPRSHELLD_COMPOSITOR_PROXY_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor2.xml"
    compositor2_interface
)

qt_add_executable(
    hyprshelld-dbus-contract-test
    dbus_contract_test.cpp
    ${HYPRSHELLD_COORDINATOR_PROXY_SOURCES}
    ${HYPRSHELLD_CONFIG_PROXY_SOURCES}
    ${HYPRSHELLD_COMPONENT_MANAGER_PROXY_SOURCES}
    ${HYPRSHELLD_COMPONENT_CONFIG_PROXY_SOURCES}
    ${HYPRSHELLD_COMPONENT_RUNTIME_PROXY_SOURCES}
    ${HYPRSHELLD_COMPOSITOR_PROXY_SOURCES}
)

target_include_directories(
    hyprshelld-dbus-contract-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_compile_definitions(
    hyprshelld-dbus-contract-test
    PRIVATE
        HYPRSHELLD_COORDINATOR_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Coordinator1.xml"
        HYPRSHELLD_TRAY_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Tray1.xml"
        HYPRSHELLD_AUDIO_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Audio1.xml"
        HYPRSHELLD_MICROPHONE_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Microphone1.xml"
        HYPRSHELLD_CONFIG_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
        HYPRSHELLD_WALLPAPER_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Wallpaper1.xml"
        HYPRSHELLD_COMPONENT_MANAGER_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentManager1.xml"
        HYPRSHELLD_UNIT_CONVERTER_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.UnitConverter1.xml"
        HYPRSHELLD_COMPONENT_CONFIG_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentConfig1.xml"
        HYPRSHELLD_COMPONENT_RUNTIME_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentRuntime1.xml"
        HYPRSHELLD_COMPOSITOR_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor1.xml"
)

target_link_libraries(
    hyprshelld-dbus-contract-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME dbus-contract
    COMMAND hyprshelld-dbus-contract-test
)

qt_add_executable(
    hyprshelld-coordinator-policy-test
    coordinator_policy_test.cpp
)

target_link_libraries(
    hyprshelld-coordinator-policy-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-coordinator-core
)

add_test(
    NAME coordinator-policy
    COMMAND hyprshelld-coordinator-policy-test
)

qt_add_executable(
    hyprshelld-surface-plan-test
    surface_plan_test.cpp
)

target_link_libraries(
    hyprshelld-surface-plan-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-component-core
)

add_test(
    NAME surface-plan
    COMMAND hyprshelld-surface-plan-test
)

qt_add_executable(
    hyprshelld-component-plan-test
    component_plan_test.cpp
)

target_link_libraries(
    hyprshelld-component-plan-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-coordinator-core
)

add_test(
    NAME component-plan
    COMMAND hyprshelld-component-plan-test
)

qt_add_executable(hyprshelld-area-catalog-test area_catalog_test.cpp)
target_link_libraries(hyprshelld-area-catalog-test PRIVATE Qt6::Test hyprshelld-coordinator-core)
add_test(NAME area-catalog COMMAND hyprshelld-area-catalog-test)

qt_add_executable(hyprshelld-portal-area-provider-test portal_area_provider_test.cpp)
target_link_libraries(hyprshelld-portal-area-provider-test PRIVATE Qt6::Test hyprshelld-coordinator-core)
add_test(NAME portal-area-provider COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    --config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf --
    $<TARGET_FILE:hyprshelld-portal-area-provider-test>)

qt_add_executable(hyprshelld-unit-converter-service-test unit_converter_service_test.cpp)
target_link_libraries(hyprshelld-unit-converter-service-test PRIVATE Qt6::Test hyprshelld-coordinator-core)
add_test(NAME unit-converter-service COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    $<TARGET_FILE:hyprshelld-unit-converter-service-test>)

qt_add_executable(hyprshelld-plugin-permissions-test plugin_permissions_test.cpp)
target_link_libraries(hyprshelld-plugin-permissions-test PRIVATE Qt6::Test hyprshelld-coordinator-core)
add_test(NAME plugin-permissions COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    -- $<TARGET_FILE:hyprshelld-plugin-permissions-test>)

qt_add_executable(hyprshelld-area-fixture-coordinator area_fixture_coordinator.cpp)
target_link_libraries(hyprshelld-area-fixture-coordinator PRIVATE hyprshelld-coordinator-entry)

qt_add_executable(
    hyprshelld-component-runtime-health-test
    component_runtime_health_test.cpp
)

target_link_libraries(
    hyprshelld-component-runtime-health-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-coordinator-core
)

add_test(
    NAME component-runtime-health
    COMMAND hyprshelld-component-runtime-health-test
)

qt_add_executable(
    hyprshelld-component-plan-source-test
    component_plan_source_test.cpp
)

target_link_libraries(
    hyprshelld-component-plan-source-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-coordinator-core
)

add_test(
    NAME component-plan-source
    COMMAND hyprshelld-component-plan-source-test
)

qt_add_executable(
    hyprshelld-component-plan-hydrator-test
    component_plan_hydrator_test.cpp
)

target_link_libraries(
    hyprshelld-component-plan-hydrator-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-coordinator-core
)

qt_add_executable(
    hyprshelld-component-contract-test
    component_contract_test.cpp
)

target_link_libraries(
    hyprshelld-component-contract-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-component-core
)

add_test(
    NAME component-contract
    COMMAND hyprshelld-component-contract-test
)

qt_add_executable(
    hyprshelld-component-settings-schema-test
    component_settings_schema_test.cpp
)

target_link_libraries(
    hyprshelld-component-settings-schema-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-component-core
)

add_test(
    NAME component-settings-schema
    COMMAND hyprshelld-component-settings-schema-test
)

qt_add_executable(
    hyprshelld-declarative-document-test
    declarative_document_test.cpp
)

target_link_libraries(
    hyprshelld-declarative-document-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-component-core
)

add_test(
    NAME declarative-document
    COMMAND hyprshelld-declarative-document-test
)

set(
    HYPRSHELLD_COMPONENT_DEFAULTS_FILE
    "${PROJECT_SOURCE_DIR}/data/defaults/components.json"
)
set(
    HYPRSHELLD_WORKSPACE_SCHEMA_FILE
    "${PROJECT_SOURCE_DIR}/data/components/io.github.coastlinesec.hyprshelld.workspace-switcher/settings.schema.json"
)

qt_add_executable(hyprshelld-calendard-component-test calendard_component_test.cpp)
target_compile_definitions(hyprshelld-calendard-component-test PRIVATE
    HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
    HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}")
target_link_libraries(hyprshelld-calendard-component-test PRIVATE Qt6::Core Qt6::Test
    hyprshelld-configd-core hyprshelld-componentd-core hyprshelld-searchd-gio)
add_test(NAME calendard-component COMMAND hyprshelld-calendard-component-test)

qt_add_executable(hyprshelld-emaild-component-test emaild_component_test.cpp)
target_compile_definitions(hyprshelld-emaild-component-test PRIVATE
    HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
    HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}")
target_link_libraries(hyprshelld-emaild-component-test PRIVATE Qt6::Core Qt6::Test
    hyprshelld-application-gate hyprshelld-configd-core
    hyprshelld-componentd-core hyprshelld-searchd-gio)
add_test(NAME emaild-component COMMAND hyprshelld-emaild-component-test)

include(emaild.cmake)

qt_add_executable(hyprshelld-calendard-activation-test calendard_activation_test.cpp
    ../src/calendard/application_lifecycle.cpp ../src/calendard/application_lifecycle.h
    ../src/calendard/application_preferences.cpp ../src/calendard/application_preferences.h)
target_compile_definitions(hyprshelld-calendard-activation-test PRIVATE
    HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
    HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}"
    CALENDARD_EXECUTABLE="$<TARGET_FILE:hyprshelld-calendard>"
    HYPRSHELLD_EMAIL_PATH="/unverified-test-peer"
    HYPRSHELLD_SETTINGS_EXECUTABLE_PATH="/not-used-by-test")
target_link_libraries(hyprshelld-calendard-activation-test PRIVATE Qt6::Core Qt6::DBus Qt6::Quick Qt6::Test
    hyprshelld-application-lifecycle hyprshelld-configd-core hyprshelld-client)
add_dependencies(hyprshelld-calendard-activation-test hyprshelld-calendard)

qt_add_executable(hyprshelld-emaild-disable-lifecycle-test
    emaild_disable_lifecycle_test.cpp)
set(HYPRSHELLD_EMAILD_ACTIVATION_SERVICE_DIRECTORY
    "${CMAKE_CURRENT_BINARY_DIR}/emaild-activation-services")
set(HYPRSHELLD_EMAILD_ACTIVATION_FAILURE_SENTINEL
    "${CMAKE_CURRENT_BINARY_DIR}/emaild-activation-failure")
file(MAKE_DIRECTORY "${HYPRSHELLD_EMAILD_ACTIVATION_SERVICE_DIRECTORY}")
file(GENERATE
    OUTPUT "${HYPRSHELLD_EMAILD_ACTIVATION_SERVICE_DIRECTORY}/org.hyprshelld.Email1.service"
    CONTENT "[D-BUS Service]\nName=org.hyprshelld.Email1\nExec=$<TARGET_FILE:hyprshelld-emaild-disable-lifecycle-test> --engine-endpoint\n")
configure_file(emaild_activation_session.conf.in
    "${CMAKE_CURRENT_BINARY_DIR}/emaild_activation_session.conf" @ONLY)
target_compile_definitions(hyprshelld-emaild-disable-lifecycle-test PRIVATE
    HYPRSHELLD_EMAIL_TEST_EXECUTABLE="$<TARGET_FILE:hyprshelld-email>"
    HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
    HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}"
    HYPRSHELLD_EMAILD_ACTIVATION_FAILURE_SENTINEL="${HYPRSHELLD_EMAILD_ACTIVATION_FAILURE_SENTINEL}")
target_link_libraries(hyprshelld-emaild-disable-lifecycle-test PRIVATE
    Qt6::Core Qt6::DBus Qt6::Test hyprshelld-configd-core)
add_dependencies(hyprshelld-emaild-disable-lifecycle-test hyprshelld-email)

qt_add_executable(hyprshelld-email-client-test email_client_test.cpp)
target_link_libraries(hyprshelld-email-client-test PRIVATE
    Qt6::Core Qt6::DBus Qt6::Gui Qt6::Test hyprshelld-email-client)
add_test(NAME email-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-email-client-test>")
set_tests_properties(email-client PROPERTIES TIMEOUT 90 LABELS "email;dbus")

qt_add_executable(hyprshelld-calendar-event-test calendar_event_test.cpp)
target_link_libraries(hyprshelld-calendar-event-test PRIVATE hyprshelld-calendar Qt6::Test PkgConfig::CALENDAR_EDS)
add_test(NAME calendar-event COMMAND hyprshelld-calendar-event-test)
add_test(NAME calendar-eds-isolated COMMAND "$<TARGET_FILE:Python3::Interpreter>"
    "${CMAKE_CURRENT_SOURCE_DIR}/calendar_isolated_test.py"
    "$<TARGET_FILE:hyprshelld-calendar-event-test>")
set_tests_properties(calendar-eds-isolated PROPERTIES TIMEOUT 180 LABELS "calendar;integration")
qt_add_executable(hyprshelld-calendar-agenda-test calendar_agenda_test.cpp)
target_compile_definitions(hyprshelld-calendar-agenda-test PRIVATE
    AGENDA_EXECUTABLE="$<TARGET_FILE:hyprshelld-agenda-read>")
target_link_libraries(hyprshelld-calendar-agenda-test PRIVATE hyprshelld-calendar Qt6::Test PkgConfig::CALENDAR_EDS)
add_dependencies(hyprshelld-calendar-agenda-test hyprshelld-agenda-read)
add_test(NAME calendar-agenda-isolated COMMAND "$<TARGET_FILE:Python3::Interpreter>"
    "${CMAKE_CURRENT_SOURCE_DIR}/calendar_isolated_test.py"
    "$<TARGET_FILE:hyprshelld-calendar-agenda-test>" visibleLocalSource)
add_test(NAME calendar-agenda-quick-isolated COMMAND "$<TARGET_FILE:Python3::Interpreter>"
    "${CMAKE_CURRENT_SOURCE_DIR}/calendar_isolated_test.py"
    "$<TARGET_FILE:hyprshelld-calendar-agenda-test>" quickActions)
set_tests_properties(calendar-agenda-isolated calendar-agenda-quick-isolated
    PROPERTIES TIMEOUT 90 LABELS "calendar;integration")
add_test(NAME calendard-manifest-schema COMMAND "$<TARGET_FILE:Python3::Interpreter>"
    "${CMAKE_CURRENT_SOURCE_DIR}/calendard_manifest_schema_test.py")

qt_add_executable(
    hyprshelld-component-configuration-test
    component_configuration_test.cpp
)

target_compile_definitions(
    hyprshelld-component-configuration-test
    PRIVATE
        HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
        HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}"
        HYPRSHELLD_SOURCE_COMPONENT_DIR="${PROJECT_SOURCE_DIR}/data/components"
)

target_include_directories(
    hyprshelld-component-configuration-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src/configd"
)

target_link_libraries(
    hyprshelld-component-configuration-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-component-core
        hyprshelld-componentd-core
)

add_test(
    NAME component-configuration
    COMMAND hyprshelld-component-configuration-test
)

qt_add_executable(
    hyprshelld-hyprland-configuration-test
    hyprland_configuration_test.cpp
)

target_compile_definitions(
    hyprshelld-hyprland-configuration-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_SOURCE_MANIFEST_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/source-manifest-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_TEMPLATE_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland-template.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_CATALOG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/catalog.schema.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/action-catalog.schema.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_GENERATION_MANIFEST_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/generation-manifest.schema.json"
        HYPRSHELLD_HYPRLAND_SOURCE_MANIFEST_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/source-manifest.schema.json"
        HYPRSHELLD_HYPRLAND_056_FIXTURE_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/v0.56.1.scalar-options.json"
        HYPRSHELLD_HYPRLAND_055_FIXTURE_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/v0.55.0.scalar-options.json"
        HYPRSHELLD_HYPRLAND_DELTA_FIXTURE_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/v0.55.0-to-v0.56.1.delta.json"
        HYPRSHELLD_HYPRLAND_SOURCE_MANIFEST_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/source-manifest.json"
)

target_link_libraries(
    hyprshelld-hyprland-configuration-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-hyprland-core
)

add_test(
    NAME hyprland-configuration
    COMMAND hyprshelld-hyprland-configuration-test
)

qt_add_executable(
    hyprshelld-hyprland-monitor-profile-test
    hyprland_monitor_profile_test.cpp
)

target_compile_definitions(
    hyprshelld-hyprland-monitor-profile-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

target_link_libraries(
    hyprshelld-hyprland-monitor-profile-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-hyprland-core
)

add_test(
    NAME hyprland-monitor-profile
    COMMAND hyprshelld-hyprland-monitor-profile-test
)

qt_add_executable(
    hyprshelld-hyprland-input-device-inventory-test
    hyprland_input_device_inventory_test.cpp
)

target_link_libraries(
    hyprshelld-hyprland-input-device-inventory-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-hyprland-core
)

add_test(
    NAME hyprland-input-device-inventory
    COMMAND hyprshelld-hyprland-input-device-inventory-test
)

qt_add_executable(
    hyprshelld-keyboard-shortcut-reference-test
    keyboard_shortcut_reference_test.cpp
)

target_compile_definitions(
    hyprshelld-keyboard-shortcut-reference-test
    PRIVATE
        HYPRSHELLD_LEGACY_SHORTCUT_REFERENCE_FILE="${PROJECT_SOURCE_DIR}/src/hyprland/resources/keyboard-shortcuts-reference-v1.json"
)

target_link_libraries(
    hyprshelld-keyboard-shortcut-reference-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-hyprland-core
)

add_test(
    NAME keyboard-shortcut-reference
    COMMAND hyprshelld-keyboard-shortcut-reference-test
)

qt_add_executable(
    hyprshelld-compositor-identity-test
    compositor_identity_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-identity-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-identity
    COMMAND hyprshelld-compositor-identity-test
)

find_program(HYPRSHELLD_NODE_EXECUTABLE NAMES node REQUIRED)

qt_add_executable(
    hyprshelld-compositor-canonical-json-test
    compositor_canonical_json_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-canonical-json-test
    PRIVATE
        HYPRSHELLD_NODE_EXECUTABLE="${HYPRSHELLD_NODE_EXECUTABLE}"
)

target_link_libraries(
    hyprshelld-compositor-canonical-json-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-canonical-json
    COMMAND hyprshelld-compositor-canonical-json-test
)

qt_add_executable(
    hyprshelld-compositor-authority-records-test
    compositor_authority_records_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-authority-records-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-authority-records
    COMMAND hyprshelld-compositor-authority-records-test
)

qt_add_executable(
    hyprshelld-compositor-authority-cas-reducer-test
    compositor_authority_cas_reducer_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-authority-cas-reducer-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-authority-cas-reducer
    COMMAND hyprshelld-compositor-authority-cas-reducer-test
)

qt_add_executable(
    hyprshelld-compositor-startup-reducer-test
    compositor_startup_reducer_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-startup-reducer-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-startup-reducer
    COMMAND hyprshelld-compositor-startup-reducer-test
)

qt_add_executable(
    hyprshelld-compositor-observed-authority-facts-test
    compositor_observed_authority_facts_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-observed-authority-facts-test
    PRIVATE
        QT_NO_DEBUG
        HYPRSHELLD_HYPRLAND_V1_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-observed-authority-facts-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-observed-authority-facts
    COMMAND hyprshelld-compositor-observed-authority-facts-test
)

qt_add_executable(
    hyprshelld-compositor-settled-v2-startup-facts-test
    compositor_settled_v2_startup_facts_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-settled-v2-startup-facts-test
    PRIVATE
        QT_NO_DEBUG
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-settled-v2-startup-facts-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-settled-v2-startup-facts
    COMMAND hyprshelld-compositor-settled-v2-startup-facts-test
)

qt_add_executable(
    hyprshelld-compositor-settled-v2-pending-observation-test
    compositor_settled_v2_pending_observation_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-settled-v2-pending-observation-test
    PRIVATE
        QT_NO_DEBUG
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-settled-v2-pending-observation-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-settled-v2-pending-observation
    COMMAND hyprshelld-compositor-settled-v2-pending-observation-test
)

qt_add_executable(
    hyprshelld-compositor-settled-v2-generation-byte-graph-test
    compositor_settled_v2_generation_byte_graph_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-settled-v2-generation-byte-graph-test
    PRIVATE
        QT_NO_DEBUG
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_TEMPLATE_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland-template.json"
)

target_link_libraries(
    hyprshelld-compositor-settled-v2-generation-byte-graph-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-settled-v2-generation-byte-graph
)

add_test(
    NAME compositor-settled-v2-generation-byte-graph
    COMMAND hyprshelld-compositor-settled-v2-generation-byte-graph-test
)

qt_add_executable(
    hyprshelld-compositor-ordinary-pending-record-test
    compositor_ordinary_pending_record_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-ordinary-pending-record-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-ordinary-pending-record-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-ordinary-pending-record
    COMMAND hyprshelld-compositor-ordinary-pending-record-test
)

qt_add_executable(
    hyprshelld-compositor-desired-v1-observation-test
    compositor_desired_v1_observation_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-desired-v1-observation-test
    PRIVATE
        QT_NO_DEBUG
        HYPRSHELLD_HYPRLAND_V1_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_ACTION_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-desired-v1-observation-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-desired-v1-observation
    COMMAND hyprshelld-compositor-desired-v1-observation-test
)

qt_add_executable(
    hyprshelld-compositor-desired-migration-reducer-test
    compositor_desired_migration_reducer_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-desired-migration-reducer-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V1_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_ACTION_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
        HYPRSHELLD_MIGRATION_MANIFEST_FILE="${PROJECT_SOURCE_DIR}/../restart-proof-repair-migration-manifest.md"
        HYPRSHELLD_SOURCE_MANIFEST_V2_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/source-manifest-v2.json"
)

target_link_libraries(
    hyprshelld-compositor-desired-migration-reducer-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-v2-core
)

add_test(
    NAME compositor-desired-migration-reducer
    COMMAND hyprshelld-compositor-desired-migration-reducer-test
)

qt_add_executable(
    hyprshelld-compositor-legacy-transaction-records-test
    compositor_legacy_transaction_records_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-legacy-transaction-records-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V1_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_ACTION_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-legacy-transaction-records-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-legacy-transaction-records
)

add_test(
    NAME compositor-legacy-transaction-records
    COMMAND hyprshelld-compositor-legacy-transaction-records-test
)

qt_add_executable(
    hyprshelld-compositor-legacy-entrypoint-records-test
    compositor_legacy_entrypoint_records_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-legacy-entrypoint-records-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-legacy-entrypoint-records
)

add_test(
    NAME compositor-legacy-entrypoint-records
    COMMAND hyprshelld-compositor-legacy-entrypoint-records-test
)

qt_add_executable(
    hyprshelld-compositor-dormant-generation-verifier-test
    compositor_dormant_generation_verifier_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-dormant-generation-verifier-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_TEMPLATE_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland-template.json"
)

target_link_libraries(
    hyprshelld-compositor-dormant-generation-verifier-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-generation-verifier
)

add_test(
    NAME compositor-dormant-generation-verifier
    COMMAND hyprshelld-compositor-dormant-generation-verifier-test
)

qt_add_executable(
    hyprshelld-compositor-dormant-generation-v1-verifier-test
    compositor_dormant_generation_v1_verifier_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-dormant-generation-v1-verifier-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_GENERATION_MANIFEST_FIXTURE_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/generation-manifest.json"
)

target_link_libraries(
    hyprshelld-compositor-dormant-generation-v1-verifier-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-dormant-generation-v1-verifier
)

add_test(
    NAME compositor-dormant-generation-v1-verifier
    COMMAND hyprshelld-compositor-dormant-generation-v1-verifier-test
)

qt_add_executable(
    hyprshelld-compositor-reachable-v1-preflight-test
    compositor_reachable_v1_preflight_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-reachable-v1-preflight-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V1_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_ACTION_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_MIGRATION_MANIFEST_FILE="${PROJECT_SOURCE_DIR}/../restart-proof-repair-migration-manifest.md"
        HYPRSHELLD_SOURCE_MANIFEST_V2_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/source-manifest-v2.json"
)

target_link_libraries(
    hyprshelld-compositor-reachable-v1-preflight-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-reachable-v1-preflight
)

add_test(
    NAME compositor-reachable-v1-preflight
    COMMAND hyprshelld-compositor-reachable-v1-preflight-test
)

# Compile the dormant capture implementation directly so its deterministic
# checkpoint seam exists only in this focused test binary. The normal dormant
# archive, production compositor, install graph, and exported ABI stay clean.
qt_add_executable(
    hyprshelld-compositor-dormant-v1-filesystem-capture-test
    compositor_dormant_v1_filesystem_capture_test.cpp
    "${PROJECT_SOURCE_DIR}/src/compositord/dormant_v1_filesystem_capture.cpp"
)

target_compile_definitions(
    hyprshelld-compositor-dormant-v1-filesystem-capture-test
    PRIVATE
        HYPRSHELLD_DORMANT_V1_CAPTURE_TEST_HOOKS=1
)

target_include_directories(
    hyprshelld-compositor-dormant-v1-filesystem-capture-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-compositor-dormant-v1-filesystem-capture-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-reachable-v1-preflight
)

add_test(
    NAME compositor-dormant-v1-filesystem-capture
    COMMAND hyprshelld-compositor-dormant-v1-filesystem-capture-test
)

# Compile the implementation directly so its deterministic syscall/checkpoint
# seam exists only in this focused binary. The normal dormant archive has no
# hook ABI and no production target links or installs it.
qt_add_executable(
    hyprshelld-compositor-dormant-fixed-record-capture-test
    compositor_dormant_fixed_record_capture_test.cpp
    "${PROJECT_SOURCE_DIR}/src/compositord/dormant_fixed_record_capture.cpp"
)

target_compile_definitions(
    hyprshelld-compositor-dormant-fixed-record-capture-test
    PRIVATE
        HYPRSHELLD_DORMANT_FIXED_RECORD_CAPTURE_TEST_HOOKS=1
)

target_include_directories(
    hyprshelld-compositor-dormant-fixed-record-capture-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-compositor-dormant-fixed-record-capture-test
    PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME compositor-dormant-fixed-record-capture
    COMMAND hyprshelld-compositor-dormant-fixed-record-capture-test
)

# Compile the pathless generation-tree capture directly so deterministic
# checkpoint/syscall/allocation seams exist only in this focused binary. The
# ordinary dormant archive and every production/install target stay hook-free.
qt_add_executable(
    hyprshelld-compositor-dormant-v2-generation-tree-capture-test
    compositor_dormant_v2_generation_tree_capture_test.cpp
    "${PROJECT_SOURCE_DIR}/src/compositord/dormant_v2_generation_tree_capture.cpp"
)

target_compile_definitions(
    hyprshelld-compositor-dormant-v2-generation-tree-capture-test
    PRIVATE
        HYPRSHELLD_DORMANT_V2_GENERATION_TREE_CAPTURE_TEST_HOOKS=1
)

target_include_directories(
    hyprshelld-compositor-dormant-v2-generation-tree-capture-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-compositor-dormant-v2-generation-tree-capture-test
    PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME compositor-dormant-v2-generation-tree-capture
    COMMAND hyprshelld-compositor-dormant-v2-generation-tree-capture-test
)

qt_add_executable(
    hyprshelld-compositor-captured-observed-authority-facts-test
    compositor_captured_observed_authority_facts_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-captured-observed-authority-facts-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V1_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_V1_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-captured-observed-authority-facts-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-captured-observed-authority-facts
)

add_test(
    NAME compositor-captured-observed-authority-facts
    COMMAND hyprshelld-compositor-captured-observed-authority-facts-test
)

qt_add_executable(
    hyprshelld-compositor-captured-settled-v2-generation-byte-graph-test
    compositor_captured_settled_v2_generation_byte_graph_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-captured-settled-v2-generation-byte-graph-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-captured-settled-v2-generation-byte-graph-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-captured-settled-v2-generation-byte-graph
)

add_test(
    NAME compositor-captured-settled-v2-generation-byte-graph
    COMMAND hyprshelld-compositor-captured-settled-v2-generation-byte-graph-test
)

qt_add_executable(
    hyprshelld-compositor-activation-requirement-test
    compositor_activation_requirement_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-activation-requirement-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-activation-classifier
)

add_test(
    NAME compositor-activation-requirement
    COMMAND hyprshelld-compositor-activation-requirement-test
)

find_program(HYPRSHELLD_LUAC_EXECUTABLE NAMES luac REQUIRED)
find_program(HYPRSHELLD_LUA_EXECUTABLE NAMES lua REQUIRED)
find_program(HYPRSHELLD_HYPRLAND_EXECUTABLE NAMES Hyprland REQUIRED)

qt_add_executable(
    hyprshelld-compositor-renderer-test
    compositor_renderer_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-renderer-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v2.json"
        HYPRSHELLD_HYPRLAND_V2_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v2/config.schema.json"
        HYPRSHELLD_HYPRLAND_V2_TEMPLATE_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland-template.json"
        HYPRSHELLD_HYPRLAND_V2_SOURCE_MANIFEST_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/source-manifest-v2.json"
        HYPRSHELLD_HYPRLAND_V2_GENERATION_MANIFEST_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/generation-manifest-v2.json"
        HYPRSHELLD_LUAC_EXECUTABLE="${HYPRSHELLD_LUAC_EXECUTABLE}"
        HYPRSHELLD_LUA_EXECUTABLE="${HYPRSHELLD_LUA_EXECUTABLE}"
        HYPRSHELLD_HYPRLAND_EXECUTABLE="${HYPRSHELLD_HYPRLAND_EXECUTABLE}"
)

target_link_libraries(
    hyprshelld-compositor-renderer-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-core
)

add_test(
    NAME compositor-renderer
    COMMAND hyprshelld-compositor-renderer-test
)

qt_add_executable(
    hyprshelld-compositor-service-test
    compositor_service_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-service-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-compositord-service
)

add_test(
    NAME compositor-service
    COMMAND hyprshelld-compositor-service-test
)

qt_add_executable(hyprshelld-notification-fixture
    ../src/notificationd/main.cpp
    ../src/notificationd/notification_service.cpp ../src/notificationd/notification_service.h
    ../src/notificationd/history_preference.cpp ../src/notificationd/history_preference.h
    notification_peer_fixture.cpp)
target_compile_definitions(hyprshelld-notification-fixture PRIVATE
    HYPRSHELLD_NOTIFICATION_RECHECK_MS=500
    HYPRSHELLD_LOCK_NOTIFICATION_EXECUTABLE="fixture"
    HYPRSHELLD_CONFIGD_EXECUTABLE="fixture"
    HYPRSHELLD_WEATHERD_EXECUTABLE="fixture"
    HYPRSHELLD_CLOCKD_EXECUTABLE="fixture"
    HYPRSHELLD_BARD_EXECUTABLE="fixture" HYPRSHELLD_EMAILD_EXECUTABLE="fixture")
target_include_directories(hyprshelld-notification-fixture PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-notification-fixture PRIVATE Qt6::Core Qt6::DBus PkgConfig::Systemd)

qt_add_executable(hyprshelld-notification-dbus-test notification_dbus_test.cpp notification_peer_fixture.cpp
    ../src/qml/HyprShelld/Client/notification_receiver_info.cpp
    ../src/qml/HyprShelld/Client/notification_receiver_info.h
    ../src/qml/HyprShelld/Client/notification_banner_client.cpp
    ../src/qml/HyprShelld/Client/notification_banner_client.h)
target_include_directories(hyprshelld-notification-dbus-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-notification-dbus-test PRIVATE Qt6::DBus Qt6::Qml Qt6::Test)
target_compile_definitions(hyprshelld-notification-dbus-test PRIVATE HYPRSHELLD_NOTIFICATIOND_PATH="fixture")
add_dependencies(hyprshelld-notification-dbus-test hyprshelld-notificationd hyprshelld-notification-fixture hyprshelld-lock-notification)
add_test(NAME notification-dbus COMMAND hyprshelld-notification-dbus-test)
set_tests_properties(notification-dbus PROPERTIES
    TIMEOUT 55
    ENVIRONMENT "HYPRSHELLD_TEST_NOTIFICATIOND=$<TARGET_FILE:hyprshelld-notification-fixture>;HYPRSHELLD_INSTALLED_NOTIFICATIOND=$<TARGET_FILE:hyprshelld-notificationd>;HYPRSHELLD_TEST_LOCK_PREVIEW=$<TARGET_FILE:hyprshelld-lock-notification>;HYPRSHELLD_TEST_BUS_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
)

qt_add_executable(hyprshelld-lock-request-test lock_request_test.cpp)
target_link_libraries(hyprshelld-lock-request-test PRIVATE hyprshelld-lock-runtime Qt6::Test)
add_test(NAME lock-request COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-lock-request-test>")
set_tests_properties(lock-request PROPERTIES TIMEOUT 35)
qt_add_executable(hyprshelld-idle-lock-test idle_lock_test.cpp
    ../src/qml/HyprShelld/Client/idle_lock_client.cpp
    ../src/qml/HyprShelld/Client/idle_lock_client.h)
target_link_libraries(hyprshelld-idle-lock-test PRIVATE hyprshelld-idle-runtime Qt6::Qml Qt6::Test)
add_test(NAME idle-lock COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-idle-lock-test>")
set_tests_properties(idle-lock PROPERTIES TIMEOUT 50)

foreach(login_test IN ITEMS system startup-status desktop-session)
    string(REPLACE "-" "_" login_test_source "${login_test}")
    qt_add_executable(hyprshelld-login-${login_test}-test login_${login_test_source}_test.cpp)
    if(login_test STREQUAL "system")
        target_link_libraries(hyprshelld-login-${login_test}-test PRIVATE hyprshelld-login-system Qt6::Test)
    else()
        target_link_libraries(hyprshelld-login-${login_test}-test PRIVATE hyprshelld-login-startup Qt6::Test Threads::Threads)
    endif()
    add_test(NAME login-${login_test} COMMAND hyprshelld-login-${login_test}-test)
    set_tests_properties(login-${login_test} PROPERTIES TIMEOUT 30)
endforeach()
qt_add_executable(hyprshelld-login-system-dbus-test login_system_dbus_test.cpp)
target_link_libraries(hyprshelld-login-system-dbus-test PRIVATE hyprshelld-login-system Qt6::Test)
add_test(NAME login-system-dbus COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-login-system-dbus-test>")
set_tests_properties(login-system-dbus PROPERTIES TIMEOUT 40)
target_compile_definitions(hyprshelld-login-startup-status-test PRIVATE
    HSD_LOGIN_STATUS_HELPER="$<TARGET_FILE:hyprshelld-login-status>")
add_dependencies(hyprshelld-login-startup-status-test hyprshelld-login-status)

qt_add_executable(hyprshelld-login-client-test login_client_test.cpp
    ../src/qml/HyprShelld/Client/login_client.cpp ../src/qml/HyprShelld/Client/login_client.h)
target_include_directories(hyprshelld-login-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-login-client-test PRIVATE hyprshelld-login-profile Qt6::DBus Qt6::Qml Qt6::Test)
add_test(NAME login-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-login-client-test>")
set_tests_properties(login-client PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-login-profile-test login_profile_test.cpp)
target_link_libraries(hyprshelld-login-profile-test PRIVATE Qt6::Gui Qt6::Test hyprshelld-login-profile)
target_compile_definitions(hyprshelld-login-profile-test PRIVATE
    LOGIN_IMAGE_WORKER="$<TARGET_FILE:hyprshelld-login-image>"
    WALLPAPER_IMAGE_WORKER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_dependencies(hyprshelld-login-profile-test hyprshelld-login-image hyprshelld-wallpaper-image)
add_test(NAME login-profile COMMAND hyprshelld-login-profile-test)
set_tests_properties(login-profile PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
qt_add_executable(hyprshelld-login-publication-test login_publication_test.cpp)
target_link_libraries(hyprshelld-login-publication-test PRIVATE Qt6::Gui Qt6::Test hyprshelld-login-publication)
target_compile_definitions(hyprshelld-login-publication-test PRIVATE
    WALLPAPER_IMAGE_WORKER="$<TARGET_FILE:hyprshelld-wallpaper-image>"
    CONFIGD_EXECUTABLE="$<TARGET_FILE:hyprshelld-configd>")
add_dependencies(hyprshelld-login-publication-test hyprshelld-wallpaper-image hyprshelld-configd)
add_test(NAME login-publication COMMAND hyprshelld-login-publication-test)
set_tests_properties(login-publication PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
qt_add_executable(hyprshelld-login-snapshot-test login_snapshot_test.cpp)
target_link_libraries(hyprshelld-login-snapshot-test PRIVATE hyprshelld-login-snapshot Qt6::Test)
add_test(NAME login-snapshot COMMAND hyprshelld-login-snapshot-test)
set_tests_properties(login-snapshot PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-color-client-test color_client_test.cpp)
qt_add_executable(hyprshelld-accounts-client-test accounts_client_test.cpp)
target_link_libraries(hyprshelld-accounts-client-test PRIVATE hyprshelld-client Qt6::Test)
target_include_directories(hyprshelld-accounts-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME accounts-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-accounts-client-test>")
set_tests_properties(accounts-client PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(hyprshelld-accounts-handoff-test accounts_handoff_test.cpp
    ../src/calendard/accounts_handoff.cpp ../src/calendard/accounts_handoff.h)
target_link_libraries(hyprshelld-accounts-handoff-test PRIVATE hyprshelld-client
    hyprshelld-calendar Qt6::DBus Qt6::Test PkgConfig::CALENDAR_EDS)
target_include_directories(hyprshelld-accounts-handoff-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME accounts-handoff COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-accounts-handoff-test>")
set_tests_properties(accounts-handoff PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(hyprshelld-accounts-eds-module-test accounts_eds_module_test.cpp)
target_link_libraries(hyprshelld-accounts-eds-module-test PRIVATE Qt6::Core Qt6::DBus Qt6::Test PkgConfig::CALENDAR_EDS)
target_compile_definitions(hyprshelld-accounts-eds-module-test PRIVATE
    EDS_CREDENTIAL_MODULE="$<TARGET_FILE:hyprshelld-eds-credentials>")
add_dependencies(hyprshelld-accounts-eds-module-test hyprshelld-eds-credentials)
add_test(NAME accounts-eds-module COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-accounts-eds-module-test>")
set_tests_properties(accounts-eds-module PROPERTIES TIMEOUT 25)

qt_add_executable(hyprshelld-accounts-calendar-test accounts_calendar_test.cpp)
target_link_libraries(hyprshelld-accounts-calendar-test PRIVATE hyprshelld-accounts-core
    Qt6::Test PkgConfig::CALENDAR_EDS)
qt_add_executable(hyprshelld-calendar-connected-test calendar_connected_test.cpp)
target_link_libraries(hyprshelld-calendar-connected-test PRIVATE hyprshelld-calendar Qt6::Test PkgConfig::CALENDAR_EDS)
target_compile_definitions(hyprshelld-calendar-connected-test PRIVATE AGENDA_EXECUTABLE="$<TARGET_FILE:hyprshelld-agenda-read>")
add_dependencies(hyprshelld-calendar-connected-test hyprshelld-agenda-read)
set(HYPRSHELLD_TEST_EDS_BUILD "" CACHE PATH "Explicit qualified private EDS build for connected-calendar tests")
if(NOT HYPRSHELLD_TEST_EDS_BUILD STREQUAL "")
    add_test(NAME accounts-calendar-isolated COMMAND "$<TARGET_FILE:Python3::Interpreter>"
        "${CMAKE_CURRENT_SOURCE_DIR}/calendar_connected_test.py"
        --build "${HYPRSHELLD_TEST_EDS_BUILD}" --test "$<TARGET_FILE:hyprshelld-accounts-calendar-test>"
        --module "$<TARGET_FILE:hyprshelld-eds-credentials>")
    set_tests_properties(accounts-calendar-isolated PROPERTIES TIMEOUT 240 LABELS "calendar;accounts;integration")
    add_test(NAME calendar-connected-isolated COMMAND "$<TARGET_FILE:Python3::Interpreter>"
        "${CMAKE_CURRENT_SOURCE_DIR}/calendar_connected_test.py"
        --build "${HYPRSHELLD_TEST_EDS_BUILD}" --test "$<TARGET_FILE:hyprshelld-calendar-connected-test>"
        --module "$<TARGET_FILE:hyprshelld-eds-credentials>")
    set_tests_properties(calendar-connected-isolated PROPERTIES TIMEOUT 240 LABELS "calendar;integration")
endif()

qt_add_executable(hyprshelld-credential-vault-test credential_vault_test.cpp)
target_link_libraries(hyprshelld-credential-vault-test PRIVATE hyprshelld-accounts-core PkgConfig::Secret Qt6::Test)
add_test(NAME credential-vault COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-credential-vault-test>")
set_tests_properties(credential-vault PROPERTIES TIMEOUT 40 ENVIRONMENT "G_DEBUG=fatal-criticals")

qt_add_dbus_adaptor(accounts_dbus_adaptor_sources
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Accounts1.xml"
    "${PROJECT_SOURCE_DIR}/src/accountsd/accounts_service.h"
    HyprShelld::AccountsService accounts1_test_adaptor Accounts1TestAdaptor)
qt_add_executable(hyprshelld-accounts-dbus-test
    accounts_dbus_test.cpp ${accounts_dbus_adaptor_sources})
target_include_directories(hyprshelld-accounts-dbus-test PRIVATE
    "${CMAKE_CURRENT_BINARY_DIR}" "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-accounts-dbus-test PRIVATE
    hyprshelld-accounts-core Qt6::Core Qt6::DBus Qt6::Test)
target_compile_definitions(hyprshelld-accounts-dbus-test PRIVATE
    ACCOUNTSD_EXECUTABLE="$<TARGET_FILE:hyprshelld-accountsd>")
add_dependencies(hyprshelld-accounts-dbus-test hyprshelld-accountsd)
add_test(NAME accounts-dbus COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-accounts-dbus-test>")
set_tests_properties(accounts-dbus PROPERTIES TIMEOUT 35)
target_link_libraries(hyprshelld-color-client-test PRIVATE hyprshelld-client Qt6::Test)
target_include_directories(hyprshelld-color-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME color-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-color-client-test>")
set_tests_properties(color-client PROPERTIES TIMEOUT 35)

qt_add_executable(hyprshelld-theme-client-test theme_client_test.cpp)
target_link_libraries(hyprshelld-theme-client-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME theme-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-theme-client-test>")
set_tests_properties(theme-client PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-colord-dbus-test colord_dbus_test.cpp)
target_link_libraries(hyprshelld-colord-dbus-test PRIVATE hyprshelld-colord-core Qt6::Test)
target_compile_definitions(hyprshelld-colord-dbus-test PRIVATE COLORD_EXECUTABLE="$<TARGET_FILE:hyprshelld-colord>")
add_dependencies(hyprshelld-colord-dbus-test hyprshelld-colord)
add_test(NAME colord-dbus COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-colord-dbus-test>")
set_tests_properties(colord-dbus PROPERTIES TIMEOUT 35)

add_test(NAME application-themes COMMAND "${Python3_EXECUTABLE}" -B
    "${CMAKE_CURRENT_SOURCE_DIR}/application_themes_test.py"
    "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "$<TARGET_FILE:hyprshelld-configd>" "$<TARGET_FILE:hyprshelld-themed>")
set_tests_properties(application-themes PROPERTIES TIMEOUT 55)

qt_add_executable(hyprshelld-hyprtoolkit-sync-test hyprtoolkit_sync_test.cpp)
target_link_libraries(hyprshelld-hyprtoolkit-sync-test PRIVATE
    hyprshelld-configd-core hyprshelld-client Qt6::Test)
target_compile_definitions(hyprshelld-hyprtoolkit-sync-test PRIVATE
    CONFIGD_EXECUTABLE="$<TARGET_FILE:hyprshelld-configd>"
    COLORD_EXECUTABLE="$<TARGET_FILE:hyprshelld-colord>")
add_dependencies(hyprshelld-hyprtoolkit-sync-test hyprshelld-configd hyprshelld-colord)
add_test(NAME hyprtoolkit-sync COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-hyprtoolkit-sync-test>")
set_tests_properties(hyprtoolkit-sync PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-colord-wallpaper-test colord_wallpaper_test.cpp)
target_link_libraries(hyprshelld-colord-wallpaper-test PRIVATE hyprshelld-colord-core Qt6::Gui Qt6::Test)
target_compile_definitions(hyprshelld-colord-wallpaper-test PRIVATE
    WALLPAPER_IMAGE_HELPER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_dependencies(hyprshelld-colord-wallpaper-test hyprshelld-wallpaper-image)
add_test(NAME colord-wallpaper COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-colord-wallpaper-test>")
set_tests_properties(colord-wallpaper PROPERTIES TIMEOUT 75)

qt_add_executable(hyprshelld-wallpaper-controller-test wallpaper_controller_test.cpp)
target_link_libraries(hyprshelld-wallpaper-controller-test PRIVATE hyprshelld-coordinator-core Qt6::Gui Qt6::Test)
target_compile_definitions(hyprshelld-wallpaper-controller-test PRIVATE
    WALLPAPER_IMAGE_HELPER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_test(NAME wallpaper-controller COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-wallpaper-controller-test>")
set_tests_properties(wallpaper-controller PROPERTIES TIMEOUT 75)

add_executable(hyprshelld-wallpaper-client-test wallpaper_client_test.cpp)
target_link_libraries(hyprshelld-wallpaper-client-test PRIVATE
    Qt6::Core Qt6::Gui Qt6::DBus Qt6::Test hyprshelld-client)
target_compile_definitions(hyprshelld-wallpaper-client-test PRIVATE
    WALLPAPER_IMAGE_WORKER="$<TARGET_FILE:hyprshelld-wallpaper-image>"
    WALLPAPER_CLIENT_LIBRARY="$<TARGET_FILE:hyprshelld-client>"
    WALLPAPER_SOURCE_DIRECTORY="${PROJECT_SOURCE_DIR}/data/wallpaper/backgrounds"
    WALLPAPER_INSTALL_LIBDIR="${CMAKE_INSTALL_FULL_LIBDIR}"
    WALLPAPER_INSTALL_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}")
add_test(NAME wallpaper-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-wallpaper-client-test>")
set_tests_properties(wallpaper-client PROPERTIES TIMEOUT 30)

add_executable(hyprshelld-wallpaper-presentation-test wallpaper_presentation_test.cpp)
target_link_libraries(hyprshelld-wallpaper-presentation-test PRIVATE
    Qt6::Core Qt6::Gui Qt6::DBus Qt6::Test hyprshelld-client)
target_compile_definitions(hyprshelld-wallpaper-presentation-test PRIVATE
    WALLPAPER_IMAGE_WORKER="$<TARGET_FILE:hyprshelld-wallpaper-image>")
add_test(NAME wallpaper-presentation COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-wallpaper-presentation-test>")
set_tests_properties(wallpaper-presentation PROPERTIES TIMEOUT 45)

qt_add_executable(
    hyprshelld-compositor-shared-visual-dbus-test
    compositor_shared_visual_dbus_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-shared-visual-dbus-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-compositord-service
)

add_test(
    NAME compositor-shared-visual-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        --
        "$<TARGET_FILE:hyprshelld-compositor-shared-visual-dbus-test>"
)

set_tests_properties(
    compositor-shared-visual-dbus
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-compositor-activation-backend-test
    compositor_activation_backend_test.cpp
)

target_link_libraries(
    hyprshelld-compositor-activation-backend-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-core
        hyprshelld-compositord-service
)

add_test(
    NAME compositor-activation-backend
    COMMAND hyprshelld-compositor-activation-backend-test
)

qt_add_executable(
    hyprshelld-compositor-entrypoint-publisher-test
    compositor_entrypoint_publisher_test.cpp
)

target_link_options(hyprshelld-compositor-entrypoint-publisher-test PRIVATE "-Wl,--wrap=fstatat")

target_link_libraries(
    hyprshelld-compositor-entrypoint-publisher-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-core
        hyprshelld-compositord-legacy-entrypoint-records
        hyprshelld-compositord-service
)

add_test(
    NAME compositor-entrypoint-publisher
    COMMAND hyprshelld-compositor-entrypoint-publisher-test
)

# Build the actual service entry point against this checkout's contracts.
qt_add_dbus_adaptor(compositor_test_adaptor
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Compositor1.xml"
    compositor_service.h HyprShelld::Compositor::CompositorService
    compositor1_adaptor Compositor1Adaptor)
qt_add_executable(hyprshelld-compositord-fixture
    ../src/compositord/main.cpp ${compositor_test_adaptor})
target_include_directories(hyprshelld-compositord-fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(hyprshelld-compositord-fixture PRIVATE
    hyprshelld-compositord-core hyprshelld-compositord-service)
target_compile_definitions(hyprshelld-compositord-fixture PRIVATE
    HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
    HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
    HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
    HYPRSHELLD_HYPRLAND_CATALOG_FILE_057="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-057.json"
    HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE_057="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-057.json"
    HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE_057="${PROJECT_SOURCE_DIR}/interfaces/hyprland/057/config.schema.json")

qt_add_executable(
    hyprshelld-hyprland-ipc-runtime-test
    hyprland_ipc_runtime_test.cpp
)

add_dependencies(hyprshelld-hyprland-ipc-runtime-test hyprshelld-compositord-fixture)
target_compile_definitions(hyprshelld-hyprland-ipc-runtime-test PRIVATE
    COMPOSITOR_FIXTURE="$<TARGET_FILE:hyprshelld-compositord-fixture>")

target_link_libraries(
    hyprshelld-hyprland-ipc-runtime-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-core
        hyprshelld-compositord-service
)

add_test(
    NAME hyprland-ipc-runtime
    COMMAND hyprshelld-hyprland-ipc-runtime-test
)

set_tests_properties(
    hyprland-ipc-runtime
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-compositor-store-test
    compositor_store_test.cpp
)
target_link_options(hyprshelld-compositor-store-test PRIVATE "-Wl,--wrap=fstatat")

target_compile_definitions(
    hyprshelld-compositor-store-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-store-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-core
)

add_test(
    NAME compositor-store
    COMMAND hyprshelld-compositor-store-test
)

# These checks observe directory metadata up to the temporary root.
# Even unrelated tests can change its link count by creating a directory.
set_tests_properties(
    compositor-dormant-v1-filesystem-capture
    compositor-entrypoint-publisher
    compositor-store
    PROPERTIES RUN_SERIAL TRUE
)

qt_add_executable(
    hyprshelld-compositor-transaction-test
    compositor_transaction_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-transaction-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_PRE_SHARED_SPACING_DEFAULT_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/pre-shared-spacing-default-desired.json"
        HYPRSHELLD_HYPRLAND_PRE_BINDINGS_QUARANTINE_DEFAULT_FILE="${PROJECT_SOURCE_DIR}/tests/fixtures/hyprland/pre-bindings-quarantine-default-desired.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-transaction-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-compositord-core
        hyprshelld-compositord-legacy-transaction-records
)

add_test(
    NAME compositor-transaction
    COMMAND hyprshelld-compositor-transaction-test
)

add_test(
    NAME manual-install
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/manual_install_test.py"
)
set_tests_properties(manual-install PROPERTIES TIMEOUT 60)
add_test(
    NAME arch-package-contract
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/arch_package_contract_test.py"
)
set_tests_properties(arch-package-contract PROPERTIES TIMEOUT 30)
add_test(
    NAME online-accounts-coverage
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/online_accounts_coverage_test.py"
)
set_tests_properties(online-accounts-coverage PROPERTIES TIMEOUT 15)

execute_process(
    COMMAND
        "${Python3_EXECUTABLE}"
        -c
        "from jsonschema import Draft202012Validator, FormatChecker"
    RESULT_VARIABLE HYPRSHELLD_JSONSCHEMA_IMPORT_RESULT
    OUTPUT_QUIET
    ERROR_QUIET
)
if(NOT HYPRSHELLD_JSONSCHEMA_IMPORT_RESULT EQUAL 0)
    message(
        FATAL_ERROR
        "The Python jsonschema package with Draft 2020-12 support is required when BUILD_TESTING is enabled"
    )
endif()

add_test(
    NAME hyprland-contract-schema
    COMMAND
        "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tools/hyprland/validate_contract.py"
        --root
        "${PROJECT_SOURCE_DIR}"
)

add_test(
    NAME hyprland-extract-contract
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland_extract_contract_test.py"
        --extractor
        "${PROJECT_SOURCE_DIR}/tools/hyprland/extract_contract.py"
)

add_test(
    NAME hyprland-extract-contract-v2
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland_extract_contract_v2_test.py"
        --extractor
        "${PROJECT_SOURCE_DIR}/tools/hyprland/extract_contract.py"
)

add_test(
    NAME hyprland-validate-contract-v2
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland_validate_contract_v2_test.py"
        --validator
        "${PROJECT_SOURCE_DIR}/tools/hyprland/validate_contract.py"
)

add_test(
    NAME hyprland-catalog-057
    COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/hyprland_catalog_057_test.py"
)

add_test(
    NAME hyprland-settings-coverage
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/hyprland_settings_coverage_test.py"
)

add_test(
    NAME legacy-shortcuts-source
    COMMAND
        "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/legacy_shortcuts_source_test.py"
        --validator
        "${PROJECT_SOURCE_DIR}/tools/hyprland/validate_legacy_shortcuts.py"
        --source
        "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/hyprland/legacy-keybindings.lua"
        --artifact
        "${PROJECT_SOURCE_DIR}/src/hyprland/resources/keyboard-shortcuts-reference-v1.json"
)

qt_add_executable(
    hyprshelld-component-store-test
    component_store_test.cpp
)

target_compile_definitions(
    hyprshelld-component-store-test
    PRIVATE
        HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
        HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}"
)

target_include_directories(
    hyprshelld-component-store-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src/configd"
)

target_link_libraries(
    hyprshelld-component-store-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-configd-core
)

add_test(
    NAME component-store
    COMMAND hyprshelld-component-store-test
)

qt_add_executable(
    hyprshelld-componentd-catalog-test
    componentd_catalog_test.cpp
)

target_compile_definitions(
    hyprshelld-componentd-catalog-test
    PRIVATE
        HYPRSHELLD_SOURCE_COMPONENT_DIR="${PROJECT_SOURCE_DIR}/data/components/io.github.coastlinesec.hyprshelld.workspace-switcher"
)

target_link_libraries(
    hyprshelld-componentd-catalog-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-componentd-core
)

add_test(
    NAME componentd-catalog
    COMMAND hyprshelld-componentd-catalog-test
)

qt_add_executable(
    hyprshelld-user-package-store-test
    user_package_store_test.cpp
)

target_link_libraries(
    hyprshelld-user-package-store-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-componentd-core
)

add_test(
    NAME user-package-store
    COMMAND hyprshelld-user-package-store-test
)

qt_add_executable(
    hyprshelld-config-store-test
    config_store_test.cpp
)

target_link_libraries(
    hyprshelld-config-store-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-configd-core
)

add_test(
    NAME config-store
    COMMAND hyprshelld-config-store-test
)

qt_add_executable(
    hyprshelld-appearance-schedule-test
    appearance_schedule_test.cpp
)

target_include_directories(
    hyprshelld-appearance-schedule-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-appearance-schedule-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-configd-core
)

add_test(
    NAME appearance-schedule
    COMMAND hyprshelld-appearance-schedule-test
)

qt_add_executable(hyprshelld-desktop-appearance-test desktop_appearance_test.cpp)
target_link_libraries(hyprshelld-desktop-appearance-test PRIVATE
    Qt6::Core Qt6::Gui Qt6::DBus Qt6::Test hyprshelld-configd-core)
add_test(NAME desktop-appearance COMMAND
    "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-desktop-appearance-test>")
set_tests_properties(desktop-appearance PROPERTIES TIMEOUT 30)

add_executable(hyprshelld-shell-theme-authority-test shell_theme_authority_test.cpp)
target_link_libraries(hyprshelld-shell-theme-authority-test PRIVATE
    Qt6::Core Qt6::Gui Qt6::DBus Qt6::Qml Qt6::Test
    hyprshelld-configd-core hyprshelld-client)
target_compile_definitions(hyprshelld-shell-theme-authority-test PRIVATE
    HYPRSHELLD_TEST_QML_IMPORT_PATH="${QT_QML_OUTPUT_DIRECTORY}")
add_test(NAME shell-theme-authority COMMAND
    "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "${CMAKE_COMMAND}" -E env QT_QPA_PLATFORM=offscreen QT_QPA_PLATFORMTHEME=generic
    QT_QPA_OFFSCREEN_NO_GLX=1 QT_QUICK_BACKEND=software
    "$<TARGET_FILE:hyprshelld-shell-theme-authority-test>")
set_tests_properties(shell-theme-authority PROPERTIES TIMEOUT 30)

qt_add_executable(
    hyprshelld-hyprsunset-controller-test
    hyprsunset_controller_test.cpp
)

target_include_directories(
    hyprshelld-hyprsunset-controller-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-hyprsunset-controller-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-configd-core
)

add_test(
    NAME hyprsunset-controller
    COMMAND hyprshelld-hyprsunset-controller-test
)

qt_add_executable(hyprshelld-time-zone-resolver-test time_zone_resolver_test.cpp)
target_link_libraries(hyprshelld-time-zone-resolver-test PRIVATE hyprshelld-time-zones Qt6::Test)
add_test(NAME time-zone-resolver COMMAND hyprshelld-time-zone-resolver-test)

qt_add_executable(hyprshelld-system-time-zone-test system_time_zone_test.cpp)
target_link_libraries(hyprshelld-system-time-zone-test PRIVATE hyprshelld-client Qt6::DBus Qt6::Test)
add_test(NAME system-time-zone COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-system-time-zone-test>")
set_tests_properties(system-time-zone PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-authentication-readiness-test authentication_readiness_test.cpp)
target_link_libraries(hyprshelld-authentication-readiness-test PRIVATE hyprshelld-client Qt6::DBus Qt6::Network Qt6::Test)
add_test(NAME authentication-readiness COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-authentication-readiness-test>")
set_tests_properties(authentication-readiness PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-screen-portal-test screen_portal_test.cpp)
target_link_libraries(hyprshelld-screen-portal-test PRIVATE hyprshelld-client Qt6::DBus Qt6::Test)
add_test(NAME screen-portal COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-screen-portal-test>")
set_tests_properties(screen-portal PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-clock-sync-test clock_sync_test.cpp)
target_link_libraries(hyprshelld-clock-sync-test PRIVATE hyprshelld-client Qt6::DBus Qt6::Test)
add_test(NAME clock-sync COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-clock-sync-test>")
set_tests_properties(clock-sync PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-manual-clock-test manual_clock_test.cpp)
target_link_libraries(hyprshelld-manual-clock-test PRIVATE hyprshelld-client Qt6::DBus Qt6::Test)
add_test(NAME manual-clock COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-manual-clock-test>")
set_tests_properties(manual-clock PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-system-time-locale-test system_time_locale_test.cpp)
target_link_libraries(hyprshelld-system-time-locale-test PRIVATE hyprshelld-client Qt6::DBus Qt6::Test)
add_test(NAME system-time-locale COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-system-time-locale-test>")
set_tests_properties(system-time-locale PROPERTIES TIMEOUT 60)

qt_add_executable(
    hyprshelld-geoclue-client-test
    geoclue_client_test.cpp
)

target_include_directories(
    hyprshelld-geoclue-client-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-geoclue-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-configd-core
)

add_test(
    NAME geoclue-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-geoclue-client-test>"
)

set_tests_properties(
    geoclue-client
    PROPERTIES
        TIMEOUT 15
)

add_test(
    NAME component-plan-hydrator
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-component-plan-hydrator-test>"
)

set_tests_properties(
    component-plan-hydrator
    PROPERTIES
        TIMEOUT 30
)

set(HYPRSHELLD_COMPONENT_CONFIG_TEST_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_COMPONENT_CONFIG_TEST_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentConfig1.xml"
    "${PROJECT_SOURCE_DIR}/src/configd/component_config_service.h"
    HyprShelld::ComponentConfigService
    component_config1_adaptor
    ComponentConfig1Adaptor
)

qt_add_executable(
    hyprshelld-component-config-dbus-test
    component_config_dbus_test.cpp
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/component_config_client.cpp"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/component_config_client.h"
    ${HYPRSHELLD_COMPONENT_CONFIG_TEST_ADAPTOR_SOURCES}
)

set_target_properties(
    hyprshelld-component-config-dbus-test
    PROPERTIES
        QT_QML_MODULE_NO_IMPORT_SCAN TRUE
)

target_compile_definitions(
    hyprshelld-component-config-dbus-test
    PRIVATE
        HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}"
        HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}"
)

target_include_directories(
    hyprshelld-component-config-dbus-test
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${PROJECT_SOURCE_DIR}/src/configd"
        "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client"
)

target_link_libraries(
    hyprshelld-component-config-dbus-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Qml
        Qt6::Test
        hyprshelld-component-core
        hyprshelld-configd-core
)

add_test(
    NAME component-config-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        --
        "$<TARGET_FILE:hyprshelld-component-config-dbus-test>"
)

add_test(NAME calendard-activation COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-calendard-activation-test>")
set_tests_properties(calendard-activation PROPERTIES TIMEOUT 90)

add_test(NAME emaild-disable-lifecycle COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_BINARY_DIR}/emaild_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-emaild-disable-lifecycle-test>")
set_tests_properties(emaild-disable-lifecycle PROPERTIES TIMEOUT 90)

set_tests_properties(
    component-config-dbus
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-component-catalog-client-test
    component_catalog_client_test.cpp
)

target_compile_definitions(
    hyprshelld-component-catalog-client-test
    PRIVATE
        HYPRSHELLD_SOURCE_COMPONENT_DIR="${PROJECT_SOURCE_DIR}/data/components"
        HYPRSHELLD_WORKSPACE_SCHEMA_FILE="${HYPRSHELLD_WORKSPACE_SCHEMA_FILE}"
)

target_include_directories(
    hyprshelld-component-catalog-client-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src/configd"
)

target_link_libraries(
    hyprshelld-component-catalog-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-configd-core
        hyprshelld-componentd-core
)

add_test(
    NAME component-catalog-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        --
        "$<TARGET_FILE:hyprshelld-component-catalog-client-test>"
)

set_tests_properties(
    component-catalog-client
    PROPERTIES
    TIMEOUT 15
)

add_executable(
    hyprshelld-component-manager-client-test
    component_manager_client_test.cpp
)

target_include_directories(
    hyprshelld-component-manager-client-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client"
)

target_link_libraries(
    hyprshelld-component-manager-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-client
)

add_test(
    NAME component-manager-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-component-manager-client-test>"
)

set_tests_properties(
    component-manager-client
    PROPERTIES
        TIMEOUT 30
)

set(HYPRSHELLD_COMPONENT_MANAGER_TEST_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_COMPONENT_MANAGER_TEST_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.ComponentManager1.xml"
    "${PROJECT_SOURCE_DIR}/src/componentd/component_manager_service.h"
    HyprShelld::ComponentManagerService
    component_manager1_adaptor
    ComponentManager1Adaptor
)

qt_add_executable(
    hyprshelld-componentd-dbus-test
    componentd_dbus_test.cpp
    ${HYPRSHELLD_COMPONENT_MANAGER_TEST_ADAPTOR_SOURCES}
)

target_include_directories(
    hyprshelld-componentd-dbus-test
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

target_compile_definitions(
    hyprshelld-componentd-dbus-test
    PRIVATE
        HYPRSHELLD_SOURCE_COMPONENT_DIR="${PROJECT_SOURCE_DIR}/data/components/io.github.coastlinesec.hyprshelld.workspace-switcher"
)

target_link_libraries(
    hyprshelld-componentd-dbus-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-component-inspector-core
        hyprshelld-componentd-core
)

add_test(
    NAME componentd-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        --
        "$<TARGET_FILE:hyprshelld-componentd-dbus-test>"
)

set_tests_properties(
    componentd-dbus
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-coordinator-dbus-test
    coordinator_dbus_test.cpp
    ${HYPRSHELLD_COORDINATOR_PROXY_SOURCES}
)

target_include_directories(
    hyprshelld-coordinator-dbus-test
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(
    hyprshelld-coordinator-dbus-test
    PRIVATE
        hyprshelld-coordinator-core
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME coordinator-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "${CMAKE_COMMAND}"
        -E
        env
        "HYPRSHELLD_COORDINATOR_EXECUTABLE=$<TARGET_FILE:hyprshelld>"
        "HYPRSHELLD_COORDINATOR1_XML=${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Coordinator1.xml"
        "$<TARGET_FILE:hyprshelld-coordinator-dbus-test>"
)

set_tests_properties(
    coordinator-dbus
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-configd-dbus-test
    configd_dbus_test.cpp
    ${HYPRSHELLD_CONFIG_PROXY_SOURCES}
)
add_dependencies(hyprshelld-configd-dbus-test hyprshelld-configd)

target_include_directories(
    hyprshelld-configd-dbus-test
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-configd-dbus-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-color-core
)

add_test(
    NAME configd-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "${CMAKE_COMMAND}"
        -E
        env
        "HYPRSHELLD_CONFIGD_EXECUTABLE=$<TARGET_FILE:hyprshelld-configd>"
        "HYPRSHELLD_CONFIG1_XML=${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Config1.xml"
        "$<TARGET_FILE:hyprshelld-configd-dbus-test>"
)

set_tests_properties(
    configd-dbus
    PROPERTIES
        TIMEOUT 30
)

add_executable(
    hyprshelld-config-client-test
    config_client_test.cpp
)
add_dependencies(hyprshelld-config-client-test hyprshelld-configd)

target_link_libraries(
    hyprshelld-config-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-client
)

add_test(
    NAME config-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "${CMAKE_COMMAND}"
        -E
        env
        "HYPRSHELLD_CONFIGD_EXECUTABLE=$<TARGET_FILE:hyprshelld-configd>"
        "$<TARGET_FILE:hyprshelld-config-client-test>"
)

set_tests_properties(
    config-client
    PROPERTIES
        TIMEOUT 60
)

add_executable(
    hyprshelld-compositor-client-test
    compositor_client_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-client-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

add_executable(
    hyprshelld-compositor-settings-helpers-test
    compositor_settings_helpers_test.cpp
)

target_compile_definitions(
    hyprshelld-compositor-settings-helpers-test
    PRIVATE
        HYPRSHELLD_HYPRLAND_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/config-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_ACTION_CATALOG_FILE="${PROJECT_SOURCE_DIR}/data/hyprland/action-catalog-v1.json"
        HYPRSHELLD_HYPRLAND_DEFAULTS_FILE="${PROJECT_SOURCE_DIR}/data/defaults/hyprland.json"
        HYPRSHELLD_HYPRLAND_CONFIG_SCHEMA_FILE="${PROJECT_SOURCE_DIR}/interfaces/hyprland/v1/config.schema.json"
)

target_link_libraries(
    hyprshelld-compositor-settings-helpers-test
    PRIVATE
        Qt6::Core
        Qt6::Test
        hyprshelld-client
        hyprshelld-hyprland-core
)

add_test(
    NAME compositor-settings-helpers
    COMMAND hyprshelld-compositor-settings-helpers-test
)

target_link_libraries(
    hyprshelld-compositor-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-client
        hyprshelld-hyprland-core
)

add_test(
    NAME compositor-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-compositor-client-test>"
)

set_tests_properties(
    compositor-client
    PROPERTIES
        TIMEOUT 60
)

add_executable(
    hyprshelld-coordinator-client-test
    coordinator_client_test.cpp
)

target_link_libraries(
    hyprshelld-coordinator-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-client
        hyprshelld-coordinator-core
)

add_test(
    NAME coordinator-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-coordinator-client-test>"
)

set_tests_properties(
    coordinator-client
    PROPERTIES
        TIMEOUT 30
)

add_executable(
    hyprshelld-component-runtime-client-test
    component_runtime_client_test.cpp
)

target_link_libraries(
    hyprshelld-component-runtime-client-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-client
)

add_test(
    NAME component-runtime-client
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-component-runtime-client-test>"
)

set_tests_properties(
    component-runtime-client
    PROPERTIES
        TIMEOUT 30
)

add_executable(
    hyprshelld-shell-runtime-status-test
    shell_runtime_status_test.cpp
)

target_link_libraries(
    hyprshelld-shell-runtime-status-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
        hyprshelld-client
)

add_test(
    NAME shell-runtime-status
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        --
        "$<TARGET_FILE:hyprshelld-shell-runtime-status-test>"
)

set_tests_properties(
    shell-runtime-status
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(hyprshelld-launcher-idle-test launcher_idle_test.cpp)
target_link_libraries(hyprshelld-launcher-idle-test PRIVATE Qt6::Quick Qt6::Test)
add_dependencies(hyprshelld-launcher-idle-test hyprshelld-uiplugin)
add_test(NAME launcher-idle
    COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        -- "${CMAKE_COMMAND}" -E env
        "QT_QPA_PLATFORM=offscreen"
        "QT_QPA_PLATFORMTHEME=generic"
        "QT_QUICK_BACKEND=rhi"
        "QSG_RHI_BACKEND=null"
        "QT_QUICK_CONTROLS_STYLE=Fusion"
        "QSG_RENDER_LOOP=threaded"
        "QML_IMPORT_PATH=${QT_QML_OUTPUT_DIRECTORY}"
        "$<TARGET_FILE:hyprshelld-launcher-idle-test>")
set_tests_properties(launcher-idle PROPERTIES LABELS "searchd;performance" TIMEOUT 90)

add_test(
    NAME qml-modules
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "${CMAKE_COMMAND}"
        -E
        env
        "QT_QPA_PLATFORM=offscreen"
        "$<TARGET_FILE:Qt6::qmltestrunner>"
        -import
        "${QT_QML_OUTPUT_DIRECTORY}"
        -input
        "${CMAKE_CURRENT_SOURCE_DIR}/qml"
)

set_tests_properties(
    qml-modules
    PROPERTIES
        # The offscreen suite runs over 1,300 cases in one process.
        TIMEOUT 300
)

# Keep the generic Basic style in coverage: its larger controls exposed real
# minimum-window layout loops and clicks outside the scroll viewport.
foreach(page IN ITEMS display_arrangement display_snapping displays_monitor_fields desktop_preview desktop_bar locations keyboard_layout_catalog keyboard_layout_preview keyboard_layouts keyboard_layout_widget scratch_pad privacy_indicator_widget weather_widget weather_app calculator_app calculator_history calculator_converter calculator_programmer clock_app clock_bar clock_focus clock_world clock_stopwatch clock_alarms weather_map keep_awake_widget night_light_widget system_monitor_widget active_window_widget active_window_panel media_widget bluetooth_widget authentication screen_sharing power_widget power_settings overview_grid control_center bar_popout_focus bar_settings_launch bar_surface_styles bar_widget_styles bar_panel_styles notification_center audio_osd audio_widget audio_settings playback_mixer microphone_widget network_widget network_traffic network_sharing network_ip_page network_credentials storage_credentials file_preferences firewall_settings incoming_firewall system_tray color_palette control_style_picker control_styles settings_styles settings_controls settings_dialogs settings_dropdowns settings_focus settings_numbers settings_selectors hyprtoolkit_card application_themes launcher_settings_page settings_page gesture_editor_geometry keyboard_journey structured_settings binding_semantics permission_semantics wallpaper_page time_settings lock_login lock_login_review idle_locking login_settings shared_typography online_accounts contact_accounts calendard email email_recipients email_attachment_reminder calendar_views calendar_editor)
    string(REPLACE "_" "-" test_page "${page}")
    add_test(
        NAME "qml-${test_page}-basic"
        COMMAND
            "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
            "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
            -- "${CMAKE_COMMAND}" -E env
            "QT_QPA_PLATFORM=offscreen"
            "QT_QPA_PLATFORMTHEME=generic"
            "QT_QUICK_CONTROLS_STYLE=Basic"
            "QT_FATAL_WARNINGS=1"
            "QTEST_DISABLE_STACK_DUMP=1"
            "$<TARGET_FILE:Qt6::qmltestrunner>"
            -import "${QT_QML_OUTPUT_DIRECTORY}"
            -input "${CMAKE_CURRENT_SOURCE_DIR}/qml/tst_${page}.qml"
    )
    set_tests_properties("qml-${test_page}-basic" PROPERTIES TIMEOUT 60)
endforeach()

# The Emaild suite exercises compose, search, inbox preferences and alert navigation.
set_tests_properties(qml-email-basic PROPERTIES TIMEOUT 150)
# The calendar view geometry suite covers both daylight-saving transitions.
set_tests_properties("qml-calendar-views-basic" PROPERTIES ENVIRONMENT "TZ=America/New_York")
# The Settings page suite exercises over 250 interactive cases in one process.
set_tests_properties("qml-settings-page-basic" PROPERTIES TIMEOUT 180)

# Pin the generic platform theme as well as the scale: the host's desktop
# theme can hide minimum-window layout failures with smaller font metrics.
foreach(scale IN ITEMS 1 1.25)
    foreach(area IN ITEMS search-result settings-compact tray-artwork)
        if(area STREQUAL "search-result")
            set(input_file tst_search_result_geometry.qml)
            set(selectors)
        elseif(area STREQUAL "tray-artwork")
            set(input_file tst_system_tray.qml)
            set(selectors SystemTray::test_tintFitsScaledScreen)
        else()
            set(input_file tst_settings_page.qml)
            set(selectors
                BarSettingsPage::test_appearanceActionsReachableAtMinimumWindow
                BarSettingsPage::test_windowsActionsReachableAtMinimumWindow
            )
        endif()
        add_test(
            NAME "${area}-generic-scale-${scale}"
            COMMAND
                "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
                "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
                -- "${CMAKE_COMMAND}" -E env
                "QT_QPA_PLATFORM=offscreen"
                "QT_QPA_PLATFORMTHEME=generic"
                "QT_QUICK_BACKEND=software"
                "QSG_RENDER_LOOP=basic"
                "QT_SCALE_FACTOR_ROUNDING_POLICY=PassThrough"
                "QT_SCALE_FACTOR=${scale}"
                "QML_DISABLE_DISK_CACHE=1"
                "$<TARGET_FILE:Qt6::qmltestrunner>"
                -import "${QT_QML_OUTPUT_DIRECTORY}"
                -input "${CMAKE_CURRENT_SOURCE_DIR}/qml/${input_file}"
                ${selectors}
        )
        set_tests_properties("${area}-generic-scale-${scale}"
            PROPERTIES TIMEOUT 60 LABELS "qml;layout")
    endforeach()
endforeach()

function(hyprshelld_add_visual_capture_test test_name input_file scale_factor)
    add_test(
        NAME "${test_name}"
        COMMAND
            "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
            "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
            --
            "${CMAKE_COMMAND}"
            -E
            env
            "QT_QPA_PLATFORM=offscreen"
            "QT_QUICK_BACKEND=software"
            "QSG_RENDER_LOOP=basic"
            "QT_SCALE_FACTOR_ROUNDING_POLICY=PassThrough"
            "QT_SCALE_FACTOR=${scale_factor}"
            "QML_DISABLE_DISK_CACHE=1"
            "$<TARGET_FILE:Qt6::qmltestrunner>"
            -import
            "${QT_QML_OUTPUT_DIRECTORY}"
            -input
            "${CMAKE_CURRENT_SOURCE_DIR}/visual/${input_file}"
    )

    set_tests_properties(
        "${test_name}"
        PROPERTIES
            LABELS "searchd;visual"
            RUN_SERIAL TRUE
            TIMEOUT 180
    )
endfunction()

hyprshelld_add_visual_capture_test(
    searchd-surface-visual
    tst_searchd_surface_visual_capture.qml
    1
)
hyprshelld_add_visual_capture_test(
    searchd-surface-visual-scale-125
    tst_searchd_surface_visual_capture.qml
    1.25
)
hyprshelld_add_visual_capture_test(
    searchd-settings-visual
    tst_launcher_settings_visual_capture.qml
    1
)
hyprshelld_add_visual_capture_test(
    searchd-settings-visual-scale-125
    tst_launcher_settings_visual_capture.qml
    1.25
)
hyprshelld_add_visual_capture_test(wallpaper-settings-visual tst_wallpaper_settings_visual_capture.qml 1)
hyprshelld_add_visual_capture_test(wallpaper-settings-visual-scale-125 tst_wallpaper_settings_visual_capture.qml 1.25)
set_tests_properties(wallpaper-settings-visual wallpaper-settings-visual-scale-125
    PROPERTIES LABELS "wallpaper;visual")
hyprshelld_add_visual_capture_test(settings-compact-visual tst_settings_compact_visual_capture.qml 1)
hyprshelld_add_visual_capture_test(time-settings-visual tst_time_visual_capture.qml 1)
hyprshelld_add_visual_capture_test(lock-login-settings-visual tst_lock_login_visual.qml 1)
hyprshelld_add_visual_capture_test(lock-login-settings-visual-scale-125 tst_lock_login_visual.qml 1.25)
hyprshelld_add_visual_capture_test(lock-login-settings-visual-scale-150 tst_lock_login_visual.qml 1.5)
hyprshelld_add_visual_capture_test(lock-login-settings-visual-scale-200 tst_lock_login_visual.qml 2)
set_tests_properties(lock-login-settings-visual lock-login-settings-visual-scale-125
    lock-login-settings-visual-scale-150 lock-login-settings-visual-scale-200
    PROPERTIES LABELS "lock-login;visual" ENVIRONMENT "QT_QPA_PLATFORMTHEME=generic;QT_QUICK_CONTROLS_STYLE=Basic")
set_tests_properties(time-settings-visual PROPERTIES LABELS "time;visual" ENVIRONMENT "QT_QPA_PLATFORMTHEME=generic")
hyprshelld_add_visual_capture_test(settings-compact-visual-scale-125 tst_settings_compact_visual_capture.qml 1.25)
hyprshelld_add_visual_capture_test(online-accounts-visual tst_online_accounts_visual.qml 1)
hyprshelld_add_visual_capture_test(online-accounts-visual-scale-125 tst_online_accounts_visual.qml 1.25)
hyprshelld_add_visual_capture_test(calendard-visual tst_calendard_visual.qml 1)
hyprshelld_add_visual_capture_test(calendard-visual-scale-125 tst_calendard_visual.qml 1.25)
hyprshelld_add_visual_capture_test(calendard-visual-scale-200 tst_calendard_visual.qml 2)
set_tests_properties(calendard-visual calendard-visual-scale-125 calendard-visual-scale-200
    PROPERTIES ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")
hyprshelld_add_visual_capture_test(emaild-visual tst_email_visual.qml 1)
hyprshelld_add_visual_capture_test(emaild-visual-scale-125 tst_email_visual.qml 1.25)
hyprshelld_add_visual_capture_test(emaild-visual-scale-150 tst_email_visual.qml 1.5)
hyprshelld_add_visual_capture_test(emaild-visual-scale-200 tst_email_visual.qml 2)
set_tests_properties(emaild-visual emaild-visual-scale-125
    emaild-visual-scale-150 emaild-visual-scale-200
    PROPERTIES LABELS "email;visual" ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")
hyprshelld_add_visual_capture_test(calendar-views-visual tst_calendar_views_visual.qml 1)
hyprshelld_add_visual_capture_test(calendar-views-visual-scale-125 tst_calendar_views_visual.qml 1.25)
hyprshelld_add_visual_capture_test(calendar-views-visual-scale-200 tst_calendar_views_visual.qml 2)
set_tests_properties(calendar-views-visual calendar-views-visual-scale-125 calendar-views-visual-scale-200
    PROPERTIES LABELS "calendar;visual" ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")
set_tests_properties(online-accounts-visual online-accounts-visual-scale-125
    PROPERTIES LABELS "accounts;visual" ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")
set_tests_properties(settings-compact-visual settings-compact-visual-scale-125
    PROPERTIES LABELS "settings;visual" ENVIRONMENT "QT_QPA_PLATFORMTHEME=generic;QML_XHR_ALLOW_FILE_READ=1")

qt_add_executable(
    hyprshelld-settings-smoke-test
    settings_smoke_test.cpp
)

target_link_libraries(
    hyprshelld-settings-smoke-test
    PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME settings-smoke
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "${CMAKE_COMMAND}"
        -E
        env
        "HYPRSHELLD_SETTINGS_EXECUTABLE=$<TARGET_FILE:hyprshelld-settings>"
        "$<TARGET_FILE:hyprshelld-settings-smoke-test>"
)

set_tests_properties(
    settings-smoke
    PROPERTIES
        TIMEOUT 30
)

set(
    HYPRSHELLD_GENERATED_SYSTEMD_DIRECTORY
    "${PROJECT_BINARY_DIR}/data/systemd"
)
if(IS_ABSOLUTE "${QT6_INSTALL_QML}")
    set(HYPRSHELLD_INSTALL_QML_DIRECTORY "${QT6_INSTALL_QML}")
else()
    set(
        HYPRSHELLD_INSTALL_QML_DIRECTORY
        "${CMAKE_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
    )
endif()

if(IS_ABSOLUTE "${HYPRSHELLD_SYSTEMD_USER_UNIT_DIR}")
    set(
        HYPRSHELLD_INSTALL_SYSTEMD_UNIT_DIRECTORY
        "${HYPRSHELLD_SYSTEMD_USER_UNIT_DIR}"
    )
else()
    set(
        HYPRSHELLD_INSTALL_SYSTEMD_UNIT_DIRECTORY
        "${CMAKE_INSTALL_PREFIX}/${HYPRSHELLD_SYSTEMD_USER_UNIT_DIR}"
    )
endif()

qt_add_executable(
    hyprshelld-systemd-unit-contract-test
    systemd_unit_contract_test.cpp
)

target_compile_definitions(
    hyprshelld-systemd-unit-contract-test
    PRIVATE
        HYPRSHELLD_SYSTEMD_UNIT_DIR="${HYPRSHELLD_GENERATED_SYSTEMD_DIRECTORY}"
        HYPRSHELLD_ACCOUNTS1_ACTIVATION_FILE="${PROJECT_BINARY_DIR}/data/dbus/org.hyprshelld.Accounts1.service"
        HYPRSHELLD_EMAIL1_ACTIVATION_FILE="${PROJECT_BINARY_DIR}/data/dbus/org.hyprshelld.Email1.service"
        HYPRSHELLD_INSTALL_COORDINATOR="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld"
        HYPRSHELLD_INSTALL_AUTH_AGENT="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-auth-agent"
        HYPRSHELLD_INSTALL_SESSION_VERIFY="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-session-verify"
        HYPRSHELLD_INSTALL_CONFIGD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-configd"
        HYPRSHELLD_INSTALL_COMPONENTD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-componentd"
        HYPRSHELLD_INSTALL_COMPOSITORD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-compositord"
        HYPRSHELLD_INSTALL_SEARCHD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-searchd"
        HYPRSHELLD_INSTALL_COLORD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-colord"
        HYPRSHELLD_INSTALL_THEMED="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-themed"
        HYPRSHELLD_INSTALL_ACCOUNTSD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-accountsd"
        HYPRSHELLD_INSTALL_EMAIL="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-email"
        HYPRSHELLD_INSTALL_EMAILD="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-emaild"
        HYPRSHELLD_INSTALL_BARD="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/bard"
        HYPRSHELLD_INSTALL_DOCKD="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/dockd"
        HYPRSHELLD_INSTALL_TRAYD="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-trayd"
        HYPRSHELLD_INSTALL_AUDIOD="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-audiod"
        HYPRSHELLD_INSTALL_LAUNCHERD="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/launcherd"
        HYPRSHELLD_INSTALL_SURFACED="${CMAKE_INSTALL_FULL_DATADIR}/hyprshelld/surfaced"
        HYPRSHELLD_INSTALL_QML="${HYPRSHELLD_INSTALL_QML_DIRECTORY}"
        HYPRSHELLD_QUICKSHELL_EXECUTABLE="${QUICKSHELL_EXECUTABLE}"
)

target_link_libraries(
    hyprshelld-systemd-unit-contract-test
    PRIVATE
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME systemd-unit-contract
    COMMAND hyprshelld-systemd-unit-contract-test
)

add_test(NAME session-start COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/session_start_test.py"
    "${PROJECT_SOURCE_DIR}/data/login/session-start.in"
    "${PROJECT_SOURCE_DIR}/data/login/session-verify.in"
    "${PROJECT_SOURCE_DIR}/data/login/login-desktop-cleanup"
    "${PROJECT_SOURCE_DIR}/data/login/login-start-shell")
set_tests_properties(session-start PROPERTIES TIMEOUT 20)

add_test(NAME session-auth-agent COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/session_auth_agent_test.py")
set_tests_properties(session-auth-agent PROPERTIES TIMEOUT 20)

find_program(
    HYPRSHELLD_SYSTEMD_ANALYZE_EXECUTABLE
    NAMES systemd-analyze
    REQUIRED
)

add_test(
    NAME systemd-unit-syntax
    COMMAND
        "${CMAKE_COMMAND}"
        "-DSYSTEMD_ANALYZE=${HYPRSHELLD_SYSTEMD_ANALYZE_EXECUTABLE}"
        "-DSOURCE_UNIT_DIRECTORY=${HYPRSHELLD_GENERATED_SYSTEMD_DIRECTORY}"
        "-DVERIFY_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/systemd-verify"
        "-DCOORDINATOR_EXECUTABLE=$<TARGET_FILE:hyprshelld>"
        "-DAUTH_AGENT_EXECUTABLE=${PROJECT_BINARY_DIR}/data/login/hyprshelld-auth-agent"
        "-DCONFIGD_EXECUTABLE=$<TARGET_FILE:hyprshelld-configd>"
        "-DCOMPONENTD_EXECUTABLE=$<TARGET_FILE:hyprshelld-componentd>"
        "-DCOMPOSITORD_EXECUTABLE=$<TARGET_FILE:hyprshelld-compositord>"
        "-DSEARCHD_EXECUTABLE=$<TARGET_FILE:hyprshelld-searchd>"
        "-DUSAGE_EXECUTABLE=$<TARGET_FILE:hyprshelld-network-usage>"
        "-DTRAYD_EXECUTABLE=$<TARGET_FILE:hyprshelld-trayd>"
        "-DAUDIOD_EXECUTABLE=$<TARGET_FILE:hyprshelld-audiod>"
        "-DCOLORD_EXECUTABLE=$<TARGET_FILE:hyprshelld-colord>"
        "-DTHEMED_EXECUTABLE=$<TARGET_FILE:hyprshelld-themed>"
        "-DACCOUNTSD_EXECUTABLE=$<TARGET_FILE:hyprshelld-accountsd>"
        "-DCALENDARD_EXECUTABLE=$<TARGET_FILE:hyprshelld-calendard>"
        "-DEMAIL_EXECUTABLE=$<TARGET_FILE:hyprshelld-email>"
        "-DEMAILD_EXECUTABLE=$<TARGET_FILE:hyprshelld-emaild>"
        "-DCONTACTS_EXECUTABLE=$<TARGET_FILE:hyprshelld-contacts>"
        "-DFILES_EXECUTABLE=$<TARGET_FILE:hyprshelld-files>"
        "-DNOTEPADD_EXECUTABLE=$<TARGET_FILE:hyprshelld-notepadd>"
        "-DWEATHER_EXECUTABLE=$<TARGET_FILE:hyprshelld-weather>"
        "-DWEATHERD_EXECUTABLE=$<TARGET_FILE:hyprshelld-weatherd>"
        "-DCALCULATOR_EXECUTABLE=$<TARGET_FILE:hyprshelld-calculatord>"
        "-DCLOCK_EXECUTABLE=$<TARGET_FILE:hyprshelld-clock>"
        "-DCLOCKD_EXECUTABLE=$<TARGET_FILE:hyprshelld-clockd>"
        "-DFILESD_EXECUTABLE=$<TARGET_FILE:hyprshelld-filesd>"
        "-DCONTACTSD_EXECUTABLE=$<TARGET_FILE:hyprshelld-contactsd>"
        "-DWALLPAPER_IMAGE_EXECUTABLE=$<TARGET_FILE:hyprshelld-wallpaper-image>"
        "-DLOCK_EXECUTABLE=$<TARGET_FILE:hyprshelld-lock>"
        "-DLOCK_HINT_EXECUTABLE=$<TARGET_FILE:hyprshelld-lock-hint>"
        "-DIDLE_EXECUTABLE=$<TARGET_FILE:hyprshelld-idle>"
        "-DHYPRPAPER_EXECUTABLE=${HYPRPAPER_EXECUTABLE}"
        "-DQUICKSHELL_EXECUTABLE=${QUICKSHELL_EXECUTABLE}"
        "-DBARD_DIRECTORY=${PROJECT_SOURCE_DIR}/src/bard"
        "-DDOCKD_DIRECTORY=${PROJECT_SOURCE_DIR}/src/dockd"
        "-DLAUNCHERD_DIRECTORY=${PROJECT_SOURCE_DIR}/src/launcherd"
        "-DSURFACED_DIRECTORY=${PROJECT_SOURCE_DIR}/src/surfaced"
        -P
        "${CMAKE_CURRENT_SOURCE_DIR}/verify_systemd_units.cmake"
)

set_tests_properties(
    systemd-unit-syntax
    PROPERTIES
        TIMEOUT 30
)

find_program(
    HYPRSHELLD_BUSCTL_EXECUTABLE
    NAMES busctl
    REQUIRED
)

find_program(
    HYPRSHELLD_DESKTOP_FILE_VALIDATE_EXECUTABLE
    NAMES desktop-file-validate
    REQUIRED
)

add_test(
    NAME staged-install
    COMMAND
        "${CMAKE_COMMAND}"
        "-DCMAKE_EXECUTABLE=${CMAKE_COMMAND}"
        "-DBUILD_DIRECTORY=${PROJECT_BINARY_DIR}"
        "-DBUILD_CONFIG=$<CONFIG>"
        "-DSTAGE_DIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/install-stage"
        "-DINSTALL_PREFIX=${CMAKE_INSTALL_PREFIX}"
        "-DINSTALL_BINDIR=${CMAKE_INSTALL_FULL_BINDIR}"
        "-DINSTALL_LIBDIR=${CMAKE_INSTALL_FULL_LIBDIR}"
        "-DINSTALL_LIBEXECDIR=${CMAKE_INSTALL_FULL_LIBEXECDIR}"
        "-DNATIVE_HYPRLOCK=${HYPRSHELLD_NATIVE_HYPRLOCK}"
        "-DINSTALL_DATADIR=${CMAKE_INSTALL_FULL_DATADIR}"
        "-DINSTALL_QMLDIR=${HYPRSHELLD_INSTALL_QML_DIRECTORY}"
        "-DINSTALL_SYSTEMD_UNIT_DIR=${HYPRSHELLD_INSTALL_SYSTEMD_UNIT_DIRECTORY}"
        "-DQML_EXECUTABLE=$<TARGET_FILE:Qt6::qmltestrunner>"
        "-DINSTALL_EDS_CREDENTIAL_MODULE_DIR=${HYPRSHELLD_EDS_CREDENTIAL_MODULE_DIR}"
        "-DDBUS_RUN_SESSION=${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "-DBUSCTL=${HYPRSHELLD_BUSCTL_EXECUTABLE}"
        "-DDBUS_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        "-DMODULE_PROBE=${CMAKE_CURRENT_SOURCE_DIR}/staged_module_probe.qml"
        "-DDESKTOP_FILE_VALIDATE=${HYPRSHELLD_DESKTOP_FILE_VALIDATE_EXECUTABLE}"
        "-DSETTINGS_SMOKE_EXECUTABLE=$<TARGET_FILE:hyprshelld-settings-smoke-test>"
        "-DSETTINGS_DESKTOP_ID=${HYPRSHELLD_SETTINGS_DESKTOP_ID}"
        "-DPROJECT_SOURCE_DIRECTORY=${PROJECT_SOURCE_DIR}"
        "-DPROJECT_BINARY_DIRECTORY=${PROJECT_BINARY_DIR}"
        -P
        "${CMAKE_CURRENT_SOURCE_DIR}/verify_staged_install.cmake"
)

set_tests_properties(
    staged-install
    PROPERTIES
        TIMEOUT 45
        RUN_SERIAL TRUE
)

qt_add_executable(
    hyprshelld-searchd-core-test
    searchd_core_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-core-test
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-core
    COMMAND hyprshelld-searchd-core-test
)

qt_add_executable(
    hyprshelld-searchd-web-search-provider-test
    searchd_web_search_provider_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-web-search-provider-test
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-web-search-provider
    COMMAND hyprshelld-searchd-web-search-provider-test
)

qt_add_executable(
    hyprshelld-searchd-filesystem-index-test
    searchd_filesystem_index_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-filesystem-index-test
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
        SQLite3::SQLite3
)

add_test(
    NAME searchd-filesystem-index
    COMMAND hyprshelld-searchd-filesystem-index-test
)

qt_add_executable(
    hyprshelld-searchd-filesystem-change-monitor-test
    searchd_filesystem_change_monitor_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-filesystem-change-monitor-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-filesystem-change-monitor
    COMMAND hyprshelld-searchd-filesystem-change-monitor-test
)

qt_add_executable(
    hyprshelld-searchd-filesystem-runtime-watch-test
    searchd_filesystem_runtime_watch_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-filesystem-runtime-watch-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-filesystem-runtime-watch
    COMMAND hyprshelld-searchd-filesystem-runtime-watch-test
)

qt_add_executable(
    hyprshelld-searchd-privacy-logging-test
    searchd_privacy_logging_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-privacy-logging-test
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-privacy-logging
    COMMAND hyprshelld-searchd-privacy-logging-test
)

qt_add_executable(
    hyprshelld-searchd-settings-route-catalog-test
    searchd_settings_route_catalog_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-settings-route-catalog-test
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-settings-route-catalog
    COMMAND hyprshelld-searchd-settings-route-catalog-test
)

qt_add_executable(
    hyprshelld-settings-route-intent-test
    settings_route_intent_test.cpp
)

target_link_libraries(
    hyprshelld-settings-route-intent-test
    PRIVATE
        hyprshelld-settings-route-intent
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME settings-route-intent
    COMMAND hyprshelld-settings-route-intent-test
)

qt_add_executable(
    hyprshelld-searchd-settings-provider-test
    searchd_settings_provider_test.cpp
)

target_include_directories(
    hyprshelld-searchd-settings-provider-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-settings-provider-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-settings-provider
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-settings-provider-test>"
)

set_tests_properties(
    searchd-settings-provider
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-searchd-document-extractor-test
    searchd_document_extractor_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-document-extractor-test
    PRIVATE
        hyprshelld-searchd-document
        Qt6::Core
)

add_test(
    NAME searchd-document-extractor
    COMMAND hyprshelld-searchd-document-extractor-test
)

qt_add_executable(
    hyprshelld-searchd-media-metadata-extractor-test
    searchd_media_metadata_extractor_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-media-metadata-extractor-test
    PRIVATE
        hyprshelld-searchd-document
        PkgConfig::Exiv2
        Qt6::Core
)

add_test(
    NAME searchd-media-metadata-extractor
    COMMAND hyprshelld-searchd-media-metadata-extractor-test
)

qt_add_executable(
    hyprshelld-searchd-user-xattr-extractor-test
    searchd_user_xattr_extractor_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-user-xattr-extractor-test
    PRIVATE
        hyprshelld-searchd-document
        Qt6::Core
)

add_test(
    NAME searchd-user-xattr-extractor
    COMMAND hyprshelld-searchd-user-xattr-extractor-test
)

# This target is intentionally explicit rather than part of the ordinary test
# suite: timing qualification must use a Release build on recorded hardware.
qt_add_executable(
    hyprshelld-searchd-performance-qualification
    searchd_performance_qualification.cpp
)

set_target_properties(
    hyprshelld-searchd-performance-qualification
    PROPERTIES
        EXCLUDE_FROM_ALL TRUE
)

target_link_libraries(
    hyprshelld-searchd-performance-qualification
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
)

qt_add_executable(
    hyprshelld-searchd-filesystem-performance-qualification
    searchd_filesystem_performance_qualification.cpp
)

set_target_properties(
    hyprshelld-searchd-filesystem-performance-qualification
    PROPERTIES
        EXCLUDE_FROM_ALL TRUE
)

target_link_libraries(
    hyprshelld-searchd-filesystem-performance-qualification
    PRIVATE
        hyprshelld-searchd-core
        Qt6::Core
)

qt_add_executable(
    hyprshelld-searchd-gio-adapter-test
    searchd_gio_adapter_test.cpp
)

pkg_check_modules(
    SearchdTestGio
    REQUIRED
    IMPORTED_TARGET
    gio-2.0>=2.80
)

target_link_libraries(
    hyprshelld-searchd-gio-adapter-test
    PRIVATE
        hyprshelld-searchd-gio
        PkgConfig::SearchdTestGio
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-gio-adapter
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-gio-adapter-test>"
)

set_tests_properties(
    searchd-gio-adapter
    PROPERTIES
        TIMEOUT 45
)

qt_add_executable(
    hyprshelld-searchd-gio-monitor-test
    searchd_gio_monitor_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-gio-monitor-test
    PRIVATE
        hyprshelld-searchd-gio
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-gio-monitor
    COMMAND hyprshelld-searchd-gio-monitor-test
)

qt_add_executable(
    hyprshelld-search1-contract-test
    search1_contract_test.cpp
)

target_include_directories(
    hyprshelld-search1-contract-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_compile_definitions(
    hyprshelld-search1-contract-test
    PRIVATE
        HYPRSHELLD_SEARCH1_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
)

target_link_libraries(
    hyprshelld-search1-contract-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME search1-contract
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-search1-contract-test>"
)

set_tests_properties(
    search1-contract
    PROPERTIES
        TIMEOUT 15
)

set(HYPRSHELLD_SEARCH_TEST_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_SEARCH_TEST_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
    "${PROJECT_SOURCE_DIR}/src/searchd/search_service.h"
    HyprShelld::Searchd::SearchService
    search1_adaptor
    Search1Adaptor
)

qt_add_executable(
    hyprshelld-searchd-dbus-test
    searchd_dbus_test.cpp
    ${HYPRSHELLD_SEARCH_TEST_ADAPTOR_SOURCES}
)

target_include_directories(
    hyprshelld-searchd-dbus-test
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${PROJECT_SOURCE_DIR}/src"
        "${PROJECT_SOURCE_DIR}/src/searchd"
)

target_compile_definitions(
    hyprshelld-searchd-dbus-test
    PRIVATE
        HYPRSHELLD_SEARCH1_XML="${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
)

target_link_libraries(
    hyprshelld-searchd-dbus-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-dbus-test>"
)

set_tests_properties(
    searchd-dbus
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-searchd-provider-runtime-test
    searchd_provider_runtime_test.cpp
)

target_include_directories(
    hyprshelld-searchd-provider-runtime-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-provider-runtime-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-provider-runtime
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-provider-runtime-test>"
)

qt_add_executable(
    hyprshelld-searchd-advanced-indexing-service-test
    searchd_advanced_indexing_service_test.cpp
)

target_link_libraries(
    hyprshelld-searchd-advanced-indexing-service-test
    PRIVATE
        hyprshelld-searchd-service
        PkgConfig::Exiv2
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-advanced-indexing-service
    COMMAND hyprshelld-searchd-advanced-indexing-service-test
)

set_tests_properties(
    searchd-advanced-indexing-service
    PROPERTIES
        TIMEOUT 30
)

set_tests_properties(
    searchd-provider-runtime
    PROPERTIES
        TIMEOUT 45
)

qt_add_executable(
    hyprshelld-searchd-settings-observer-test
    searchd_settings_observer_test.cpp
)

target_include_directories(
    hyprshelld-searchd-settings-observer-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-settings-observer-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-settings-observer
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-settings-observer-test>"
)

set_tests_properties(
    searchd-settings-observer
    PROPERTIES
        TIMEOUT 30
)

qt_add_executable(
    hyprshelld-searchd-provider-dbus-test
    searchd_provider_dbus_test.cpp
    ${HYPRSHELLD_SEARCH_TEST_ADAPTOR_SOURCES}
)

target_include_directories(
    hyprshelld-searchd-provider-dbus-test
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${PROJECT_SOURCE_DIR}/src"
        "${PROJECT_SOURCE_DIR}/src/searchd"
)

target_link_libraries(
    hyprshelld-searchd-provider-dbus-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-provider-dbus
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-provider-dbus-test>"
)

set_tests_properties(
    searchd-provider-dbus
    PROPERTIES
        TIMEOUT 45
)

qt_add_executable(
    hyprshelld-searchd-favorites-observer-test
    searchd_favorites_observer_test.cpp
)

target_include_directories(
    hyprshelld-searchd-favorites-observer-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-favorites-observer-test
    PRIVATE
        hyprshelld-searchd-service
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-favorites-observer
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-favorites-observer-test>"
)

set_tests_properties(
    searchd-favorites-observer
    PROPERTIES
        TIMEOUT 20
)

qt_add_executable(
    hyprshelld-searchd-process-test
    searchd_process_test.cpp
)

target_include_directories(
    hyprshelld-searchd-process-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-process-test
    PRIVATE
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-process
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "${CMAKE_COMMAND}"
        -E
        env
        "HYPRSHELLD_SEARCHD_EXECUTABLE=$<TARGET_FILE:hyprshelld-searchd>"
        "HYPRSHELLD_SEARCH1_XML=${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
        "$<TARGET_FILE:hyprshelld-searchd-process-test>"
)

set_tests_properties(
    searchd-process
    PROPERTIES
        TIMEOUT 30
)

add_executable(
    hyprshelld-launcher-controller-test
    launcher_controller_test.cpp
)

target_include_directories(
    hyprshelld-launcher-controller-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-launcher-controller-test
    PRIVATE
        hyprshelld-client
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME launcher-controller
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-launcher-controller-test>"
)

set_tests_properties(
    launcher-controller
    PROPERTIES
        TIMEOUT 45
)

add_executable(
    hyprshelld-searchd-surface-controller-test
    searchd_surface_controller_test.cpp
)

target_include_directories(
    hyprshelld-searchd-surface-controller-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client"
)

target_link_libraries(
    hyprshelld-searchd-surface-controller-test
    PRIVATE
        hyprshelld-client
        Qt6::Core
        Qt6::Test
)

add_test(
    NAME searchd-surface-controller
    COMMAND hyprshelld-searchd-surface-controller-test
)

set_tests_properties(
    searchd-surface-controller
    PROPERTIES
        TIMEOUT 10
)

add_executable(
    hyprshelld-searchd-controller-test
    searchd_controller_test.cpp
)

target_include_directories(
    hyprshelld-searchd-controller-test
    PRIVATE
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-controller-test
    PRIVATE
        hyprshelld-client
        Qt6::Core
        Qt6::DBus
        Qt6::Test
)

add_test(
    NAME searchd-controller
    COMMAND
        "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
        --
        "$<TARGET_FILE:hyprshelld-searchd-controller-test>"
)

set_tests_properties(
    searchd-controller
    PROPERTIES
        TIMEOUT 45
)

qt_add_executable(hyprshelld-searchd-extraction-fault-helper
    searchd_extraction_fault_helper.cpp)
target_include_directories(hyprshelld-searchd-extraction-fault-helper PRIVATE
    "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-searchd-extraction-fault-helper PRIVATE Qt6::Core)
qt_add_executable(hyprshelld-searchd-extraction-process-test
    searchd_extraction_process_test.cpp)
target_link_libraries(hyprshelld-searchd-extraction-process-test PRIVATE
    hyprshelld-searchd-service Qt6::Test)
target_compile_definitions(hyprshelld-searchd-extraction-process-test PRIVATE
    HYPRSHELLD_TEST_FAULT_HELPER="$<TARGET_FILE:hyprshelld-searchd-extraction-fault-helper>")
add_dependencies(hyprshelld-searchd-extraction-process-test
    hyprshelld-searchd-extraction-fault-helper)
add_test(NAME searchd-extraction-process COMMAND hyprshelld-searchd-extraction-process-test)
set_tests_properties(searchd-extraction-process PROPERTIES TIMEOUT 30)

foreach(extraction_test IN ITEMS
    hyprshelld-searchd-extraction-process-test
    hyprshelld-searchd-document-extractor-test
    hyprshelld-searchd-media-metadata-extractor-test
    hyprshelld-searchd-filesystem-index-test
    hyprshelld-searchd-user-xattr-extractor-test
    hyprshelld-searchd-privacy-logging-test
    hyprshelld-searchd-advanced-indexing-service-test
    hyprshelld-searchd-provider-runtime-test
    hyprshelld-searchd-settings-observer-test
    hyprshelld-searchd-provider-dbus-test)
    target_sources(${extraction_test} PRIVATE searchd_extraction_test_setup.cpp)
    target_link_libraries(${extraction_test} PRIVATE hyprshelld-searchd-core)
    target_compile_definitions(${extraction_test} PRIVATE
        HYPRSHELLD_TEST_EXTRACT_EXECUTABLE="$<TARGET_FILE:hyprshelld-extract>")
endforeach()

qt_add_executable(hyprshelld-tray-dbus-test tray_dbus_test.cpp)
target_link_libraries(hyprshelld-tray-dbus-test PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
target_compile_definitions(hyprshelld-tray-dbus-test PRIVATE
    HYPRSHELLD_TRAYD_EXECUTABLE="$<TARGET_FILE:hyprshelld-trayd>")
add_dependencies(hyprshelld-tray-dbus-test hyprshelld-trayd)
add_test(NAME tray-dbus COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-tray-dbus-test>")
set_tests_properties(tray-dbus PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-tray-client-test tray_client_test.cpp)
target_include_directories(hyprshelld-tray-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-tray-client-test PRIVATE
    hyprshelld-client Qt6::Core Qt6::DBus Qt6::Gui Qt6::Test)
add_test(NAME tray-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-tray-client-test>")
set_tests_properties(tray-client PROPERTIES TIMEOUT 40)

qt_add_executable(hyprshelld-audio-dbus-test audio_dbus_test.cpp)
target_link_libraries(hyprshelld-audio-dbus-test PRIVATE Qt6::Core Qt6::DBus Qt6::Test)
target_compile_definitions(hyprshelld-audio-dbus-test PRIVATE
    HYPRSHELLD_AUDIOD_EXECUTABLE="$<TARGET_FILE:hyprshelld-audiod>"
    HYPRSHELLD_LOCK_CONTROL_EXECUTABLE="$<TARGET_FILE:hyprshelld-lock-control>")
add_dependencies(hyprshelld-audio-dbus-test hyprshelld-audiod hyprshelld-lock-control)
add_test(NAME audio-dbus COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-audio-dbus-test>")
set_tests_properties(audio-dbus PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-networkd-links-test networkd_links_test.cpp)
target_include_directories(hyprshelld-networkd-links-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-networkd-links-test PRIVATE hyprshelld-client Qt6::Test Qt6::DBus)
add_test(NAME networkd-links COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-networkd-links-test>")
set_tests_properties(networkd-links PROPERTIES TIMEOUT 40)

add_test(NAME networkd-profile COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/networkd_profile_test.py")
qt_add_executable(hyprshelld-nm-ip-fields-test nm_ip_fields_test.cpp ../src/network/nm_ip_fields.cpp)
target_include_directories(hyprshelld-nm-ip-fields-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-nm-ip-fields-test PRIVATE Qt6::Test Qt6::Network PkgConfig::NetworkGio)
add_test(NAME nm-ip-fields COMMAND hyprshelld-nm-ip-fields-test)
qt_add_executable(hyprshelld-network-ip-client-test network_ip_client_test.cpp)
target_include_directories(hyprshelld-network-ip-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-network-ip-client-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME network-ip-client COMMAND hyprshelld-network-ip-client-test)
set_tests_properties(network-ip-client PROPERTIES TIMEOUT 30)
qt_add_executable(hyprshelld-firewall-client-test firewall_client_test.cpp)
target_include_directories(hyprshelld-firewall-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-firewall-client-test PRIVATE hyprshelld-client Qt6::Test Qt6::DBus)
add_test(NAME firewall-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-firewall-client-test>")
set_tests_properties(firewall-client PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-network-client-test network_client_test.cpp)
target_include_directories(hyprshelld-network-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-network-client-test PRIVATE hyprshelld-client Qt6::Test Qt6::DBus Qt6::Network)
add_test(NAME network-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-network-client-test>")
set_tests_properties(network-client PROPERTIES TIMEOUT 40)

foreach(backend IN ITEMS nm iwd)
    qt_add_executable(hyprshelld-${backend}-wifi-test ${backend}_wifi_backend_test.cpp)
    target_include_directories(hyprshelld-${backend}-wifi-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_link_libraries(hyprshelld-${backend}-wifi-test PRIVATE hyprshelld-client Qt6::Test Qt6::DBus)
    add_test(NAME ${backend}-wifi COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
        "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
        "$<TARGET_FILE:hyprshelld-${backend}-wifi-test>")
    set_tests_properties(${backend}-wifi PROPERTIES TIMEOUT 60)
endforeach()

qt_add_executable(hyprshelld-audio-client-test audio_client_test.cpp)
target_include_directories(hyprshelld-audio-client-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-audio-client-test PRIVATE
    hyprshelld-client Qt6::Core Qt6::DBus Qt6::Gui Qt6::Test)
add_test(NAME audio-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-audio-client-test>")
set_tests_properties(audio-client PROPERTIES TIMEOUT 40)

qt_add_executable(hyprshelld-system-monitor-test system_monitor_test.cpp
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/system_monitor_health.cpp"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/system_monitor_sensors.cpp"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/system_monitor_applications.cpp"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/system_monitor_storage.cpp"
    "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client/system_monitor_client.cpp")
target_link_libraries(hyprshelld-system-monitor-test PRIVATE hyprshelld-hyprhwmon Qt6::Qml Qt6::Test)
add_test(NAME system-monitor COMMAND hyprshelld-system-monitor-test)

qt_add_executable(hyprshelld-network-metrics-test network_metrics_test.cpp)
target_include_directories(hyprshelld-network-metrics-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-network-metrics-test PRIVATE hyprshelld-network-metrics Qt6::Test)
add_test(NAME network-metrics COMMAND hyprshelld-network-metrics-test)

qt_add_executable(hyprshelld-network-portal-test network_portal_test.cpp)
target_include_directories(hyprshelld-network-portal-test PRIVATE "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client")
target_link_libraries(hyprshelld-network-portal-test PRIVATE hyprshelld-client Qt6::Test Qt6::Network)
add_test(NAME network-portal COMMAND hyprshelld-network-portal-test)
add_test(NAME network-enrollment COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/network_enrollment_test.py")
add_test(NAME network-sharing COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/network_sharing_test.py")
add_test(NAME incoming-firewall COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/incoming_firewall_test.py")

qt_add_executable(hyprshelld-keep-awake-test keep_awake_test.cpp)
target_link_libraries(hyprshelld-keep-awake-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME keep-awake COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-keep-awake-test>")
set_tests_properties(keep-awake PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-power-actions-test power_actions_test.cpp)
target_link_libraries(hyprshelld-power-actions-test PRIVATE hyprshelld-client Qt6::Network Qt6::Test)
add_test(NAME power-actions COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-power-actions-test>")
set_tests_properties(power-actions PROPERTIES TIMEOUT 60)

qt_add_executable(hyprshelld-power-battery-test power_battery_test.cpp)
target_link_libraries(hyprshelld-power-battery-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME power-battery COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-power-battery-test>")
set_tests_properties(power-battery PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-power-profiles-test power_profiles_test.cpp)
target_link_libraries(hyprshelld-power-profiles-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME power-profiles COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-power-profiles-test>")
set_tests_properties(power-profiles PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-battery-warnings-dbus-test battery_warnings_dbus_test.cpp)
target_link_libraries(hyprshelld-battery-warnings-dbus-test PRIVATE Qt6::DBus Qt6::Test)
add_dependencies(hyprshelld-battery-warnings-dbus-test hyprshelld-configd)
add_test(NAME battery-warnings-dbus COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-battery-warnings-dbus-test>")
set_tests_properties(battery-warnings-dbus PROPERTIES TIMEOUT 30
    ENVIRONMENT "HYPRSHELLD_CONFIGD_EXECUTABLE=$<TARGET_FILE:hyprshelld-configd>;HYPRSHELLD_TEST_BUS_CONFIG=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf")

qt_add_executable(hyprshelld-battery-warnings-test battery_warnings_test.cpp)
target_link_libraries(hyprshelld-battery-warnings-test PRIVATE hyprshelld-battery-warnings Qt6::Test)
add_test(NAME battery-warnings COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-battery-warnings-test>")
set_tests_properties(battery-warnings PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-charge-limits-test charge_limits_test.cpp)
target_link_libraries(hyprshelld-charge-limits-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME charge-limits COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-charge-limits-test>")
set_tests_properties(charge-limits PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-backlight-test backlight_test.cpp)
target_link_libraries(hyprshelld-backlight-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME backlight COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-backlight-test>")
set_tests_properties(backlight PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-bluetooth-client-test bluetooth_client_test.cpp)
target_link_libraries(hyprshelld-bluetooth-client-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME bluetooth-client COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-bluetooth-client-test>")
set_tests_properties(bluetooth-client PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-bluetooth-agent-test bluetooth_agent_test.cpp)
target_link_libraries(hyprshelld-bluetooth-agent-test PRIVATE hyprshelld-client Qt6::Test)
add_test(NAME bluetooth-agent COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" --
    "$<TARGET_FILE:hyprshelld-bluetooth-agent-test>")
set_tests_properties(bluetooth-agent PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-contact-store-test contact_store_test.cpp)
target_link_libraries(hyprshelld-contact-store-test PRIVATE
    hyprshelld-contacts-store Qt6::Gui Qt6::Test SQLite3::SQLite3)
add_test(NAME contact-store COMMAND hyprshelld-contact-store-test)

qt_add_executable(hyprshelld-contact-performance-test contact_performance_test.cpp)
target_link_libraries(hyprshelld-contact-performance-test PRIVATE
    hyprshelld-contacts-store Qt6::Test SQLite3::SQLite3)
add_test(NAME contact-performance COMMAND hyprshelld-contact-performance-test)
set_tests_properties(contact-performance PROPERTIES TIMEOUT 180 LABELS "contacts;performance" RUN_SERIAL TRUE)
hyprshelld_add_visual_capture_test(contactsd-visual tst_contacts_visual.qml 1)
set_tests_properties(contactsd-visual PROPERTIES LABELS "contacts;visual"
    ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QPA_PLATFORMTHEME=generic")

qt_add_executable(hyprshelld-maps-test maps_test.cpp)
target_include_directories(hyprshelld-maps-test PRIVATE "${PROJECT_SOURCE_DIR}/src/qml/HyprShelld/Client")
target_link_libraries(hyprshelld-maps-test PRIVATE hyprshelld-client Qt6::Test Qt6::Gui Qt6::Qml)
add_test(NAME maps COMMAND hyprshelld-maps-test)
set_tests_properties(maps PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(hyprshelld-contact-photo-test contact_photo_test.cpp
    ../src/contacts/contact_photo.cpp ../src/contacts/contact_photo.h)
target_include_directories(hyprshelld-contact-photo-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-contact-photo-test PRIVATE Qt6::Test Qt6::Gui)
add_test(NAME contact-photo COMMAND hyprshelld-contact-photo-test)
set_tests_properties(contact-photo PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(hyprshelld-vcard-test vcard_test.cpp)
target_link_libraries(hyprshelld-vcard-test PRIVATE hyprshelld-contact-exchange Qt6::Test Qt6::Gui)
add_test(NAME vcard COMMAND hyprshelld-vcard-test)
set_tests_properties(vcard PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

qt_add_executable(hyprshelld-contact-exchange-test contact_exchange_test.cpp)
target_link_libraries(hyprshelld-contact-exchange-test PRIVATE
    hyprshelld-contact-exchange hyprshelld-contacts-store Qt6::Test)
add_test(NAME contact-exchange COMMAND hyprshelld-contact-exchange-test)

qt_add_executable(hyprshelld-email-contacts-test email_contacts_test.cpp)
target_link_libraries(hyprshelld-email-contacts-test PRIVATE hyprshelld-email-client Qt6::Test)
target_include_directories(hyprshelld-email-contacts-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME email-contacts COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-email-contacts-test>")
set_tests_properties(email-contacts PROPERTIES TIMEOUT 45 LABELS "email;dbus")

foreach(check IN ITEMS online_books contact_accounts carddav_provider contact_accounts_client)
    string(REPLACE "_" "-" name "${check}")
    set(target "hyprshelld-${name}-test")
    qt_add_executable(${target} "${check}_test.cpp")
    target_link_libraries(${target} PRIVATE Qt6::Test)
    if(check STREQUAL "online_books")
        target_link_libraries(${target} PRIVATE hyprshelld-contacts-store hyprshelld-sync-conditions)
    elseif(check STREQUAL "contact_accounts_client")
        target_sources(${target} PRIVATE ../src/settings/contact_accounts_client.cpp ../src/settings/contact_accounts_client.h)
        target_include_directories(${target} PRIVATE "${PROJECT_SOURCE_DIR}/src")
        target_compile_definitions(${target} PRIVATE HYPRSHELLD_ACCOUNTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-accountsd")
        target_link_libraries(${target} PRIVATE Qt6::Gui Qt6::DBus Qt6::Concurrent hyprshelld-application-gate)
        add_test(NAME ${name} COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
            "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" -- "$<TARGET_FILE:${target}>")
        continue()
    else()
        target_link_libraries(${target} PRIVATE hyprshelld-accounts-core hyprshelld-vcard Qt6::Gui Qt6::Network)
    endif()
    if(check STREQUAL "contact_accounts")
        add_test(NAME ${name} COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
            "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" -- "$<TARGET_FILE:${target}>")
    else()
        add_test(NAME ${name} COMMAND ${target})
    endif()
    set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

qt_add_executable(hyprshelld-contact-pipeline-test contact_pipeline_test.cpp)
target_link_libraries(hyprshelld-contact-pipeline-test PRIVATE
    hyprshelld-accounts-core hyprshelld-contacts-store Qt6::Test)
add_test(NAME contact-pipeline COMMAND hyprshelld-contact-pipeline-test)

foreach(provider IN ITEMS jmap google microsoft)
    set(target "hyprshelld-${provider}-contacts-test")
    qt_add_executable(${target} "${provider}_contacts_test.cpp")
    target_link_libraries(${target} PRIVATE
        hyprshelld-accounts-core Qt6::Network Qt6::Gui Qt6::Test)
    add_test(NAME ${provider}-contacts COMMAND ${target})
    set_tests_properties(${provider}-contacts PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

qt_add_executable(hyprshelld-secret-disk-test secret_disk_test.cpp ../src/files/secret_disk.cpp
    ../src/files/secret_folder.cpp ../src/files/secret_documents.cpp)
target_include_directories(hyprshelld-secret-disk-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(hyprshelld-secret-disk-test PRIVATE HYPRSHELLD_SECRET_DISK_TEST=1)
target_link_libraries(hyprshelld-secret-disk-test PRIVATE Qt6::Test Qt6::DBus Qt6::Gui Qt6::Concurrent
    hyprshelld-secret-volume hyprshelld-files-preferences)
add_test(NAME files-secret-disk COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf" -- "$<TARGET_FILE:hyprshelld-secret-disk-test>")
set_tests_properties(files-secret-disk PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

qt_add_executable(hyprshelld-secret-documents-test secret_documents_test.cpp ../src/files/secret_documents.cpp)
target_include_directories(hyprshelld-secret-documents-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-secret-documents-test PRIVATE Qt6::Test)
add_test(NAME files-secret-documents COMMAND hyprshelld-secret-documents-test)

qt_add_executable(hyprshelld-secret-volume-test secret_volume_test.cpp)
target_link_libraries(hyprshelld-secret-volume-test PRIVATE hyprshelld-secret-volume Qt6::Test)
add_test(NAME files-secret-volume COMMAND hyprshelld-secret-volume-test)
set_tests_properties(files-secret-volume PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)

find_program(SWTPM_EXECUTABLE swtpm)
pkg_check_modules(FilesTestTpm QUIET IMPORTED_TARGET tss2-esys tss2-mu tss2-tcti-swtpm)
if(SWTPM_EXECUTABLE AND FilesTestTpm_FOUND)
    pkg_check_modules(FilesTestCrypt REQUIRED IMPORTED_TARGET libcryptsetup)
    qt_add_executable(hyprshelld-secret-tpm-test secret_tpm_test.cpp
        ../src/files/secret_tpm.cpp ../src/files/secret_volume.cpp)
    target_include_directories(hyprshelld-secret-tpm-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
    target_compile_definitions(hyprshelld-secret-tpm-test PRIVATE HYPRSHELLD_HAVE_TPM2=1 HYPRSHELLD_TEST_SWTPM=1)
    target_link_libraries(hyprshelld-secret-tpm-test PRIVATE Qt6::Test PkgConfig::FilesTestTpm PkgConfig::FilesTestCrypt)
    add_test(NAME files-secret-tpm COMMAND hyprshelld-secret-tpm-test)
    set_tests_properties(files-secret-tpm PROPERTIES TIMEOUT 180 RUN_SERIAL TRUE)
endif()

qt_add_executable(hyprshelld-files-opener-test document_opener_test.cpp)
target_link_libraries(hyprshelld-files-opener-test PRIVATE hyprshelld-files-core Qt6::Test)
add_test(NAME files-opener COMMAND hyprshelld-files-opener-test)

qt_add_executable(hyprshelld-files-scale-test files_scale_test.cpp)
target_link_libraries(hyprshelld-files-scale-test PRIVATE hyprshelld-files-core Qt6::Test)
add_test(NAME files-scale COMMAND hyprshelld-files-scale-test)
set_tests_properties(files-scale PROPERTIES TIMEOUT 150 LABELS "performance")

foreach(name IN ITEMS preferences session)
    qt_add_executable(hyprshelld-files-${name}-test file_${name}_test.cpp)
    target_link_libraries(hyprshelld-files-${name}-test PRIVATE hyprshelld-files-preferences Qt6::Test)
    add_test(NAME files-${name} COMMAND hyprshelld-files-${name}-test)
endforeach()
qt_add_executable(hyprshelld-files-model-test file_model_test.cpp)
target_link_libraries(hyprshelld-files-model-test PRIVATE hyprshelld-files-core Qt6::Test)
add_test(NAME files-model COMMAND hyprshelld-files-model-test)

qt_add_executable(hyprshelld-drive-authorization-test drive_authorization_test.cpp ../src/files/drive_authorization.cpp)
target_link_libraries(hyprshelld-drive-authorization-test PRIVATE Qt6::Test hyprshelld-accounts-core hyprshelld-application-gate)
add_test(NAME drive-authorization COMMAND hyprshelld-drive-authorization-test)

qt_add_executable(hyprshelld-drive-sync-test drive_sync_test.cpp ../src/files/drive_sync.cpp)
target_link_libraries(hyprshelld-drive-sync-test PRIVATE Qt6::Test hyprshelld-transfers hyprshelld-drive-access)
target_include_directories(hyprshelld-drive-sync-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME drive-sync COMMAND hyprshelld-drive-sync-test)

qt_add_executable(hyprshelld-graph-drive-test graph_drive_test.cpp ../src/files/graph_drive.cpp ../src/files/drive_http.cpp)
target_link_libraries(hyprshelld-graph-drive-test PRIVATE Qt6::Test Qt6::Network hyprshelld-transfers)
target_include_directories(hyprshelld-graph-drive-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME graph-drive COMMAND hyprshelld-graph-drive-test)

qt_add_executable(hyprshelld-dropbox-drive-test dropbox_drive_test.cpp ../src/files/dropbox_drive.cpp ../src/files/drive_http.cpp)
target_link_libraries(hyprshelld-dropbox-drive-test PRIVATE Qt6::Test Qt6::Network hyprshelld-transfers)
target_include_directories(hyprshelld-dropbox-drive-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME dropbox-drive COMMAND hyprshelld-dropbox-drive-test)

qt_add_executable(hyprshelld-google-drive-test google_drive_test.cpp ../src/files/google_drive.cpp ../src/files/drive_http.cpp)
target_link_libraries(hyprshelld-google-drive-test PRIVATE Qt6::Test Qt6::Network hyprshelld-transfers)
target_include_directories(hyprshelld-google-drive-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME google-drive COMMAND hyprshelld-google-drive-test)

qt_add_executable(hyprshelld-dav-drive-test dav_drive_test.cpp ../src/files/dav_drive.cpp)
target_link_libraries(hyprshelld-dav-drive-test PRIVATE Qt6::Test Qt6::Network hyprshelld-transfers)
target_include_directories(hyprshelld-dav-drive-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
add_test(NAME dav-drive COMMAND hyprshelld-dav-drive-test)

qt_add_executable(hyprshelld-files-media-test file_media_test.cpp)
target_link_libraries(hyprshelld-files-media-test PRIVATE hyprshelld-files-core Qt6::Test Qt6::Quick)
add_test(NAME files-media COMMAND hyprshelld-files-media-test)
set_tests_properties(files-media PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

foreach(part IN ITEMS details recovery library archive)
    qt_add_executable(hyprshelld-files-${part}-test file_${part}_test.cpp)
    target_link_libraries(hyprshelld-files-${part}-test PRIVATE hyprshelld-files-core Qt6::Test)
    add_test(NAME files-${part} COMMAND hyprshelld-files-${part}-test)
endforeach()

target_link_libraries(hyprshelld-files-archive-test PRIVATE libzip::zip)

qt_add_executable(hyprshelld-files-storage-test storage_locations_test.cpp
    ../src/settings/network_credentials.cpp ../src/settings/network_credentials.h)
target_link_libraries(hyprshelld-files-storage-test PRIVATE hyprshelld-files-core Qt6::Concurrent Qt6::Test PkgConfig::CalendarAppGio)
add_test(NAME files-storage COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "${CMAKE_COMMAND}" -E env "HSD_TEST_NO_KEYRING=1" "$<TARGET_FILE:hyprshelld-files-storage-test>")
set_tests_properties(files-storage PROPERTIES TIMEOUT 40 ENVIRONMENT "G_DEBUG=fatal-criticals")

qt_add_executable(hyprshelld-files-view-test files_view_test.cpp)
target_link_libraries(hyprshelld-files-view-test PRIVATE
    hyprshelld-files-core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Test)
target_compile_definitions(hyprshelld-files-view-test PRIVATE
    FILES_QML_PATH="${QT_QML_OUTPUT_DIRECTORY}"
    FILES_WINDOW_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/visual/FilesWindowFixture.qml"
    FILES_MAIN="${PROJECT_SOURCE_DIR}/src/files/Main.qml")
add_dependencies(hyprshelld-files-view-test hyprshelld-files)
add_test(NAME files-view COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "${CMAKE_COMMAND}" -E env "FILES_TEST_SERVICE=$<TARGET_FILE:hyprshelld-files>"
    "$<TARGET_FILE:hyprshelld-files-view-test>")
set_tests_properties(files-view PROPERTIES TIMEOUT 60 ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=generic;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;QT_FATAL_WARNINGS=1;QTEST_DISABLE_STACK_DUMP=1")

qt_add_executable(hyprshelld-files-actions-test file_actions_test.cpp)
target_link_libraries(hyprshelld-files-actions-test PRIVATE hyprshelld-files-core Qt6::Gui Qt6::Test)
add_test(NAME files-actions COMMAND hyprshelld-files-actions-test)
set_tests_properties(files-actions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

foreach(part IN ITEMS engine queue)
    qt_add_executable(hyprshelld-transfer-${part}-test transfer_${part}_test.cpp)
    target_link_libraries(hyprshelld-transfer-${part}-test PRIVATE hyprshelld-transfers Qt6::Test)
    add_test(NAME transfer-${part} COMMAND hyprshelld-transfer-${part}-test)
    set_tests_properties(transfer-${part} PROPERTIES TIMEOUT 75)
endforeach()

qt_add_executable(hyprshelld-notepadd-document-test notepadd_document_test.cpp)
target_link_libraries(hyprshelld-notepadd-document-test PRIVATE hyprshelld-notepadd-core Qt6::Test)
add_test(NAME notepadd-document COMMAND hyprshelld-notepadd-document-test)

qt_add_executable(hyprshelld-notepadd-library-test notepadd_library_test.cpp)
target_link_libraries(hyprshelld-notepadd-library-test PRIVATE hyprshelld-notepadd-core Qt6::Gui Qt6::Test SQLite3::SQLite3)
add_test(NAME notepadd-library COMMAND hyprshelld-notepadd-library-test)
set_tests_properties(notepadd-library PROPERTIES TIMEOUT 40)

qt_add_executable(hyprshelld-notepadd-sync-test notepadd_sync_test.cpp)
target_link_libraries(hyprshelld-notepadd-sync-test PRIVATE hyprshelld-notepadd-core Qt6::Test SQLite3::SQLite3)
add_test(NAME notepadd-sync COMMAND hyprshelld-notepadd-sync-test)
set_tests_properties(notepadd-sync PROPERTIES TIMEOUT 40 ENVIRONMENT "QT_FATAL_WARNINGS=1")

qt_add_executable(hyprshelld-notepadd-nextcloud-live-test notepadd_nextcloud_live_test.cpp)
target_link_libraries(hyprshelld-notepadd-nextcloud-live-test PRIVATE
    hyprshelld-notepadd-core hyprshelld-accounts-core Qt6::Test)
add_test(NAME notepadd-nextcloud-live COMMAND hyprshelld-notepadd-nextcloud-live-test)
set_tests_properties(notepadd-nextcloud-live PROPERTIES TIMEOUT 180 SKIP_RETURN_CODE 77 LABELS live)

foreach(check IN ITEMS imap content)
    add_test(NAME fastmail-notes-${check}
        COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/fastmail_notes_${check}_test.py")
    set_tests_properties(fastmail-notes-${check} PROPERTIES TIMEOUT 15 LABELS "email;notes")
endforeach()

foreach(feature IN ITEMS indent highlighter image markup preview image_import image_export local_images
                         organization trash backup backup_archive backup_file diff versions history pattern find statistics editor_statistics
                         dictionary spelling spacing print_layout print_queue pdf_export editor_print markdown)
    string(REPLACE "_" "-" test_feature "${feature}")
    qt_add_executable(hyprshelld-notepadd-${test_feature}-test notepadd_${feature}_test.cpp)
    target_link_libraries(hyprshelld-notepadd-${test_feature}-test PRIVATE hyprshelld-notepadd-core Qt6::Gui Qt6::Test)
    add_test(NAME notepadd-${test_feature} COMMAND hyprshelld-notepadd-${test_feature}-test)
    set_tests_properties(notepadd-${test_feature} PROPERTIES TIMEOUT 30
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=generic;QT_FATAL_WARNINGS=1")
endforeach()
target_link_libraries(hyprshelld-notepadd-dictionary-test PRIVATE hyprshelld-spelling)
target_link_libraries(hyprshelld-notepadd-print-layout-test PRIVATE PkgConfig::PopplerCpp)
target_link_libraries(hyprshelld-notepadd-print-queue-test PRIVATE PkgConfig::Cups)
target_link_libraries(hyprshelld-notepadd-editor-print-test PRIVATE PkgConfig::PopplerCpp)
target_link_libraries(hyprshelld-notepadd-local-images-test PRIVATE Qt6::Quick)
target_link_libraries(hyprshelld-notepadd-trash-test PRIVATE SQLite3::SQLite3)
target_link_libraries(hyprshelld-notepadd-history-test PRIVATE SQLite3::SQLite3)
target_link_libraries(hyprshelld-notepadd-versions-test PRIVATE SQLite3::SQLite3)
target_link_libraries(hyprshelld-notepadd-backup-archive-test PRIVATE libzip::zip)
target_link_libraries(hyprshelld-notepadd-backup-test PRIVATE SQLite3::SQLite3 libzip::zip)

qt_add_executable(hyprshelld-scratch-pad-test scratch_pad_test.cpp)
target_link_libraries(hyprshelld-scratch-pad-test PRIVATE hyprshelld-scratch-pad Qt6::Test)
add_test(NAME notepadd-scratch-pad COMMAND hyprshelld-scratch-pad-test)
set_tests_properties(notepadd-scratch-pad PROPERTIES TIMEOUT 30)

qt_add_executable(hyprshelld-notepadd-recovery-test notepadd_recovery_test.cpp)
target_link_libraries(hyprshelld-notepadd-recovery-test PRIVATE hyprshelld-notepadd-core Qt6::Test SQLite3::SQLite3)
add_test(NAME notepadd-recovery COMMAND hyprshelld-notepadd-recovery-test)
set_tests_properties(notepadd-recovery PROPERTIES TIMEOUT 40)

qt_add_executable(hyprshelld-notepadd-launch-test notepadd_launch_test.cpp)
target_link_libraries(hyprshelld-notepadd-launch-test PRIVATE hyprshelld-application-gate Qt6::Test Qt6::DBus)
target_compile_definitions(hyprshelld-notepadd-launch-test PRIVATE
    HYPRSHELLD_COMPONENT_DEFAULTS_FILE="${HYPRSHELLD_COMPONENT_DEFAULTS_FILE}")
add_dependencies(hyprshelld-notepadd-launch-test hyprshelld-notepadd)
add_test(NAME notepadd-launch COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "${CMAKE_COMMAND}" -E env "NOTEPADD_TEST_SERVICE=$<TARGET_FILE:hyprshelld-notepadd>"
    "$<TARGET_FILE:hyprshelld-notepadd-launch-test>")
set_tests_properties(notepadd-launch PROPERTIES TIMEOUT 45)

qt_add_executable(hyprshelld-notepadd-view-test notepadd_view_test.cpp)
target_link_libraries(hyprshelld-notepadd-view-test PRIVATE
    hyprshelld-calculator-core hyprshelld-notepadd-core PkgConfig::Cups Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Test)
target_compile_definitions(hyprshelld-notepadd-view-test PRIVATE
    NOTEPADD_QML_PATH="${QT_QML_OUTPUT_DIRECTORY}"
    NOTEPADD_WINDOW_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/visual/NotepaddWindowFixture.qml")
add_dependencies(hyprshelld-notepadd-view-test hyprshelld-notepadd)
add_test(NAME notepadd-view COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-notepadd-view-test>")
set_tests_properties(notepadd-view PROPERTIES TIMEOUT 120 ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=generic;QT_QUICK_BACKEND=software;QT_QUICK_CONTROLS_STYLE=Basic;QT_FATAL_WARNINGS=1;QTEST_DISABLE_STACK_DUMP=1")

qt_add_executable(hyprshelld-weather-forecast-test weather_forecast_test.cpp)
target_link_libraries(hyprshelld-weather-forecast-test PRIVATE hyprshelld-weather-core Qt6::Test)
add_test(NAME weather-forecast COMMAND hyprshelld-weather-forecast-test)

qt_add_executable(hyprshelld-weather-places-test weather_places_test.cpp)
target_link_libraries(hyprshelld-weather-places-test PRIVATE hyprshelld-weather-core Qt6::Test)
add_test(NAME weather-places COMMAND hyprshelld-weather-places-test)

foreach(name IN ITEMS service live outlook explore resilience)
    qt_add_executable(hyprshelld-weather-${name}-test weather_${name}_test.cpp)
    target_link_libraries(hyprshelld-weather-${name}-test PRIVATE hyprshelld-weather-core Qt6::Test)
    add_test(NAME weather-${name} COMMAND hyprshelld-weather-${name}-test)
endforeach()

qt_add_executable(hyprshelld-weather-alerts-test weather_alerts_test.cpp)
target_link_libraries(hyprshelld-weather-alerts-test PRIVATE hyprshelld-weather-core Qt6::Test)
add_test(NAME weather-alerts COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}" -- $<TARGET_FILE:hyprshelld-weather-alerts-test>)

qt_add_executable(hyprshelld-weather-map-test weather_map_test.cpp ../src/weather/maps.cpp ../src/weather/maps.h)
target_include_directories(hyprshelld-weather-map-test PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-weather-map-test PRIVATE Qt6::Gui Qt6::Network Qt6::Qml Qt6::Test)
add_test(NAME weather-map COMMAND hyprshelld-weather-map-test)

qt_add_executable(hyprshelld-weather-launch-test weather_launch_test.cpp)
target_link_libraries(hyprshelld-weather-launch-test PRIVATE hyprshelld-application-gate Qt6::Test Qt6::DBus)
target_compile_definitions(hyprshelld-weather-launch-test PRIVATE WEATHER_SOURCE_DIRECTORY="${PROJECT_SOURCE_DIR}")
add_dependencies(hyprshelld-weather-launch-test hyprshelld-weather hyprshelld-weatherd hyprshelld-clock hyprshelld-clockd hyprshelld-calculatord)
add_test(NAME weather-launch COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "${CMAKE_COMMAND}" -E env "WEATHER_EXECUTABLE=$<TARGET_FILE:hyprshelld-weather>"
    "WEATHERD_EXECUTABLE=$<TARGET_FILE:hyprshelld-weatherd>"
    "$<TARGET_FILE:hyprshelld-weather-launch-test>")
set_tests_properties(weather-launch PROPERTIES TIMEOUT 55)

add_test(NAME weather-qml-lint COMMAND "$<TARGET_FILE:Qt6::qmllint>" -W 0 --bare
    -I "${QT_QML_OUTPUT_DIRECTORY}" -I "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/Conditions.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherSky.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherWeek.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/Forecast.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/ForecastGraph.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/HourlyStrip.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/Main.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherAlerts.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherDetails.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherExplore.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherMap.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherOutlook.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherPreferences.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Weather/WeatherView.qml"
)

qt_add_executable(hyprshelld-clock-store-test clock_store_test.cpp)
target_link_libraries(hyprshelld-clock-store-test PRIVATE hyprshelld-clock-core Qt6::Test)
add_test(NAME clock-store COMMAND hyprshelld-clock-store-test)

qt_add_executable(hyprshelld-clock-service-test clock_service_test.cpp)
target_link_libraries(hyprshelld-clock-service-test PRIVATE hyprshelld-clock-core Qt6::Test)
add_test(NAME clock-service COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- $<TARGET_FILE:hyprshelld-clock-service-test>)

add_test(NAME clock-launch COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "${CMAKE_COMMAND}" -E env "CLOCK_EXECUTABLE=$<TARGET_FILE:hyprshelld-clock>"
    "CLOCKD_EXECUTABLE=$<TARGET_FILE:hyprshelld-clockd>"
    "$<TARGET_FILE:hyprshelld-weather-launch-test>")
set_tests_properties(clock-launch PROPERTIES TIMEOUT 55)
add_test(NAME clock-qml-lint COMMAND "$<TARGET_FILE:Qt6::qmllint>" -W 0 --bare
    -I "${QT_QML_OUTPUT_DIRECTORY}" -I "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/ClockDial.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/CityFace.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/LocalFace.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/WorldOverview.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/ClockView.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/TimerPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/AlarmPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/AlarmSound.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/StopwatchPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/WorldPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/FocusPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Clock/Main.qml")

qt_add_executable(hyprshelld-clock-alarms-test clock_alarms_test.cpp)
target_link_libraries(hyprshelld-clock-alarms-test PRIVATE hyprshelld-clock-core Qt6::Test)
add_test(NAME clock-alarms COMMAND hyprshelld-clock-alarms-test)

qt_add_executable(hyprshelld-clock-sound-test clock_sound_test.cpp)
target_link_libraries(hyprshelld-clock-sound-test PRIVATE hyprshelld-clock-core Qt6::Test)
add_test(NAME clock-sound COMMAND hyprshelld-clock-sound-test)

qt_add_executable(hyprshelld-clock-stopwatch-test clock_stopwatch_test.cpp)
target_link_libraries(hyprshelld-clock-stopwatch-test PRIVATE hyprshelld-clock-core Qt6::Test)
add_test(NAME clock-stopwatch COMMAND hyprshelld-clock-stopwatch-test)

qt_add_executable(hyprshelld-clock-world-test clock_world_test.cpp ../src/clock/world.cpp ../src/clock/world.h)
target_link_libraries(hyprshelld-clock-world-test PRIVATE hyprshelld-client hyprshelld-weather-core Qt6::Qml Qt6::Test)
add_test(NAME clock-world COMMAND hyprshelld-clock-world-test)

qt_add_executable(hyprshelld-clock-focus-test clock_focus_test.cpp)
target_link_libraries(hyprshelld-clock-focus-test PRIVATE hyprshelld-clock-core Qt6::Test)
add_test(NAME clock-focus COMMAND hyprshelld-clock-focus-test)

qt_add_executable(hyprshelld-calculator-expression-test calculator_expression_test.cpp)
target_link_libraries(hyprshelld-calculator-expression-test PRIVATE hyprshelld-calculator-core Qt6::Test)
add_test(NAME calculator-expression COMMAND hyprshelld-calculator-expression-test)
qt_add_executable(hyprshelld-calculator-units-test calculator_units_test.cpp)
target_link_libraries(hyprshelld-calculator-units-test PRIVATE hyprshelld-calculator-core Qt6::Test)
add_test(NAME calculator-units COMMAND hyprshelld-calculator-units-test)
qt_add_executable(hyprshelld-calculator-programmer-test calculator_programmer_test.cpp)
target_link_libraries(hyprshelld-calculator-programmer-test PRIVATE hyprshelld-calculator-core Qt6::Test)
add_test(NAME calculator-programmer COMMAND hyprshelld-calculator-programmer-test)
qt_add_executable(hyprshelld-calculator-model-test calculator_model_test.cpp)
target_link_libraries(hyprshelld-calculator-model-test PRIVATE hyprshelld-calculator-core Qt6::Test)
add_test(NAME calculator-model COMMAND hyprshelld-calculator-model-test)
set_tests_properties(calculator-model PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
qt_add_executable(hyprshelld-calculator-view-test calculator_view_test.cpp)
target_link_libraries(hyprshelld-calculator-view-test PRIVATE
    hyprshelld-calculator-core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Test)
target_compile_definitions(hyprshelld-calculator-view-test PRIVATE
    CALCULATOR_QML_PATH="${QT_QML_OUTPUT_DIRECTORY}"
    CALCULATOR_WINDOW="${PROJECT_SOURCE_DIR}/src/calculatord/Main.qml")
add_dependencies(hyprshelld-calculator-view-test hyprshelld-calculatord)
add_test(NAME calculator-view COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "$<TARGET_FILE:hyprshelld-calculator-view-test>")
set_tests_properties(calculator-view PROPERTIES TIMEOUT 65 ENVIRONMENT
    "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORMTHEME=generic;QT_QUICK_BACKEND=software;QT_FATAL_WARNINGS=1;QTEST_DISABLE_STACK_DUMP=1")
add_test(NAME calculator-launch COMMAND "${HYPRSHELLD_DBUS_RUN_SESSION_EXECUTABLE}"
    "--config-file=${CMAKE_CURRENT_SOURCE_DIR}/no_activation_session.conf"
    -- "${CMAKE_COMMAND}" -E env "CALCULATOR_EXECUTABLE=$<TARGET_FILE:hyprshelld-calculatord>"
    "$<TARGET_FILE:hyprshelld-weather-launch-test>")
set_tests_properties(calculator-launch PROPERTIES TIMEOUT 55)
add_test(NAME calculator-qml-lint COMMAND "$<TARGET_FILE:Qt6::qmllint>" -W 0 --bare
    -I "${QT_QML_OUTPUT_DIRECTORY}" -I "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_QML}"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Calculator/StandardPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Calculator/HistoryPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Calculator/ConverterPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Calculator/ProgrammerPage.qml"
    "${QT_QML_OUTPUT_DIRECTORY}/HyprShelld/Calculator/Main.qml")
