find_package(KF6SyntaxHighlighting REQUIRED GLOBAL)
pkg_check_modules(MD4C REQUIRED IMPORTED_TARGET md4c>=0.5)
pkg_check_modules(PCRE2_16 REQUIRED IMPORTED_TARGET GLOBAL libpcre2-16>=10.47)

qt_add_library(hyprshelld-notepadd-core STATIC
    text_document.cpp text_document.h plain_text.h editor_tabs.cpp editor_tabs.h
    editor_spelling.cpp editor_spelling.h editor_spacing.cpp editor_spacing.h
    editor_find.cpp editor_find.h find_pattern.cpp find_pattern.h
    markdown.cpp markdown.h
    editor_print.cpp editor_print.h print_layout.cpp print_layout.h
    print_queue.cpp print_queue.h pdf_export.cpp pdf_export.h
    editor_statistics.cpp editor_statistics.h text_statistics.cpp text_statistics.h
    note_library.cpp note_library.h note_storage.h note_trash.cpp
    note_versions.cpp note_versions.h note_history.cpp note_history.h note_diff.cpp note_diff.h
    note_backup.cpp note_backup.h note_backup_archive.cpp note_backup_archive.h
    note_backup_file.cpp note_backup_file.h note_local_file.h
    note_organization.cpp note_organization.h note_sync.cpp note_sync.h
    note_preview.cpp note_preview.h note_image.cpp note_image.h note_markup.cpp note_markup.h
    note_image_import.cpp note_image_import.h note_image_export.cpp note_image_export.h
    local_note_images.cpp local_note_images.h
    code_highlighter.cpp code_highlighter.h code_indent.cpp code_indent.h
    draft_store.cpp draft_store.h)
target_include_directories(hyprshelld-notepadd-core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-notepadd-core PUBLIC Qt6::Core hyprshelld-scratch-pad
    KF6::SyntaxHighlighting PRIVATE Qt6::Quick Qt6::Concurrent SQLite3::SQLite3
    PkgConfig::Cups PkgConfig::PopplerCpp PkgConfig::MD4C
    hyprshelld-spelling hyprshelld-note-mime LibXml2::LibXml2 libzip::zip PkgConfig::PCRE2_16)

qt_add_executable(hyprshelld-notepadd main.cpp note_accounts_client.cpp note_accounts_client.h)
qt_add_qml_module(hyprshelld-notepadd
    URI HyprShelld.Notepadd
    QML_FILES Main.qml EditorView.qml EditorPage.qml FindBar.qml StatisticsBar.qml CodeOptions.qml NotesSidebar.qml NoteDialog.qml NoteOrganizationDialog.qml
    SpellingOptions.qml SpellingMenu.qml AppearanceOptions.qml PrintDialog.qml MarkdownPreview.qml MarkdownLinkDialog.qml NoteReading.qml
    RecentlyDeletedDialog.qml NoteBackupDialog.qml NoteHistoryDialog.qml HistoryOptions.qml
    OriginalDialog.qml NoteImageDialog.qml LocalImageStrip.qml LocalImageGallery.qml)
target_compile_definitions(hyprshelld-notepadd PRIVATE
    HYPRSHELLD_ACCOUNTSD_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-accountsd"
    HYPRSHELLD_NOTEPADD_INSTALL_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-notepadd")
target_link_libraries(hyprshelld-notepadd PRIVATE
    Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2
    hyprshelld-notepadd-core hyprshelld-application-lifecycle hyprshelld-client hyprshelld-ui)
file(RELATIVE_PATH notepadd_library_path "${CMAKE_INSTALL_FULL_BINDIR}" "${CMAKE_INSTALL_FULL_LIBDIR}")
set_target_properties(hyprshelld-notepadd PROPERTIES INSTALL_RPATH "\$ORIGIN/${notepadd_library_path}")
install(TARGETS hyprshelld-notepadd RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
