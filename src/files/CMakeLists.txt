qt_add_library(hyprshelld-transfers STATIC
    transfer_engine.cpp transfer_engine.h transfer_queue.cpp transfer_queue.h)
target_include_directories(hyprshelld-transfers PUBLIC "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(hyprshelld-transfers PUBLIC Qt6::Core)
qt_add_library(hyprshelld-drive-access STATIC drive_schedule.cpp drive_schedule.h drive_authorization.cpp drive_authorization.h)
target_compile_definitions(hyprshelld-drive-access PRIVATE
    HYPRSHELLD_ACCOUNTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-accountsd")
target_link_libraries(hyprshelld-drive-access PUBLIC hyprshelld-application-gate hyprshelld-sync-conditions)
qt_add_executable(hyprshelld-filesd worker_main.cpp drive_sync.cpp drive_sync.h drive_dispatch.cpp drive_dispatch.h
    graph_drive.cpp graph_drive.h drive_http.cpp drive_http.h
    dropbox_drive.cpp dropbox_drive.h
    google_drive.cpp google_drive.h
    dav_drive.cpp dav_drive.h drive_local.h)
target_compile_definitions(hyprshelld-filesd PRIVATE HYPRSHELLD_FILES_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-files")
target_link_libraries(hyprshelld-filesd PRIVATE Qt6::Concurrent Qt6::Network hyprshelld-transfers hyprshelld-drive-access)
install(TARGETS hyprshelld-filesd RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

pkg_check_modules(FilesCrypt REQUIRED IMPORTED_TARGET libcryptsetup>=2.6)
pkg_check_modules(FilesTpm2 QUIET IMPORTED_TARGET tss2-esys tss2-mu tss2-tcti-device)
qt_add_library(hyprshelld-secret-volume STATIC
    secret_volume.cpp secret_volume.h secret_tpm.cpp secret_tpm.h)
target_include_directories(hyprshelld-secret-volume PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-secret-volume PUBLIC Qt6::Core PRIVATE PkgConfig::FilesCrypt)
if(FilesTpm2_FOUND)
    target_compile_definitions(hyprshelld-secret-volume PRIVATE HYPRSHELLD_HAVE_TPM2=1)
    target_link_libraries(hyprshelld-secret-volume PRIVATE PkgConfig::FilesTpm2)
endif()

qt_add_library(hyprshelld-files-core STATIC
    secret_folder.cpp secret_folder.h secret_paths.h
    secret_disk.cpp secret_disk.h secret_documents.cpp secret_documents.h
    drive_client.cpp drive_client.h
    file_archive.cpp file_archive.h
    storage_locations.cpp storage_locations.h
    file_library.cpp file_library.h
    media_preview.cpp media_preview.h
    folder_requests.cpp folder_requests.h
    file_details.cpp file_details.h file_recovery.cpp file_recovery.h
    file_actions.cpp file_actions.h
    file_model.cpp file_model.h document_opener.cpp document_opener.h document_scope.h)
target_include_directories(hyprshelld-files-core PUBLIC "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(hyprshelld-files-core PRIVATE HYPRSHELLD_FILESD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-filesd")
target_link_libraries(hyprshelld-files-core PUBLIC hyprshelld-files-preferences hyprshelld-drive-access Qt6::Core hyprshelld-transfers PRIVATE hyprshelld-secret-volume hyprshelld-share-credentials libzip::zip Qt6::DBus Qt6::Quick Qt6::Gui Qt6::Concurrent PkgConfig::CalendarAppGio PkgConfig::Systemd)

qt_add_executable(hyprshelld-files main.cpp)
add_dependencies(hyprshelld-files hyprshelld-filesd)
qt_add_qml_module(hyprshelld-files
    URI HyprShelld.Files
    QML_FILES SecretFolderDialog.qml OfflineDialog.qml DriveDialog.qml StorageDialog.qml ArchiveDialog.qml LibraryDialog.qml MediaImage.qml MediaPreviewPanel.qml Main.qml FileWorkspace.qml FilesView.qml FileBrowser.qml FileIcon.qml FileDialogs.qml
        FileOperations.qml TransfersDialog.qml RecoveryDialogs.qml)
target_link_libraries(hyprshelld-files PRIVATE
    Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 hyprshelld-files-core
    hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH files_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-files PROPERTIES INSTALL_RPATH "\$ORIGIN/${files_library_path}")
install(TARGETS hyprshelld-files RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
