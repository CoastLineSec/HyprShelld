qt_add_library(
    hyprshelld-searchd-core
    STATIC
        application_category.cpp
        application_category.h
        application_ranker.cpp
        application_ranker.h
        application_record.cpp
        application_record.h
        filesystem_name_index.cpp
        filesystem_name_index.h
        filesystem_target_policy.h
        extraction_process.cpp
        extraction_process.h
        extraction_protocol.h
        launcher_core.cpp
        launcher_core.h
        settings_route_catalog.cpp
        settings_route_catalog.h
        web_search_provider.cpp
        web_search_provider.h
)

set_target_properties(
    hyprshelld-searchd-core
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-searchd-core
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-core
    PUBLIC
        Qt6::Core
    PRIVATE
        SQLite3::SQLite3
)

target_compile_definitions(hyprshelld-searchd-core PRIVATE
    HYPRSHELLD_EXTRACT_EXECUTABLE_PATH="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-extract"
)

pkg_check_modules(
    PopplerCpp
    REQUIRED
    IMPORTED_TARGET
    poppler-cpp>=26.08
)

pkg_check_modules(Exiv2 REQUIRED IMPORTED_TARGET GLOBAL exiv2>=0.28)
pkg_check_modules(TagLib REQUIRED IMPORTED_TARGET taglib>=2.0)
pkg_check_modules(Attr REQUIRED IMPORTED_TARGET libattr>=2.5)

qt_add_library(
    hyprshelld-searchd-document
    STATIC
        document_extractor.cpp
        document_extractor.h
        extraction_deadline.h
        media_metadata_extractor.cpp
        media_metadata_extractor.h
        user_xattr_extractor.cpp
        user_xattr_extractor.h
)

set_target_properties(
    hyprshelld-searchd-document
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-searchd-document
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-document
    PUBLIC
        Qt6::Core
    PRIVATE
        PkgConfig::PopplerCpp
        PkgConfig::Exiv2
        PkgConfig::TagLib
        PkgConfig::Attr
        libzip::zip
)

target_link_libraries(
    hyprshelld-searchd-core
    PRIVATE
        hyprshelld-searchd-document
)

qt_add_executable(hyprshelld-extract extraction_worker_main.cpp)
target_link_libraries(hyprshelld-extract PRIVATE hyprshelld-searchd-document Qt6::Core)
install(TARGETS hyprshelld-extract
    RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
add_dependencies(hyprshelld-searchd-core hyprshelld-extract)

pkg_check_modules(
    Gio
    REQUIRED
    IMPORTED_TARGET
    gio-2.0>=2.80
    gio-unix-2.0>=2.80
)

qt_add_library(
    hyprshelld-searchd-gio
    STATIC
        gio_application_adapter.cpp
        gio_application_adapter.h
        gio_application_monitor.cpp
        gio_application_monitor.h
        gio_search_uri_opener.cpp
        gio_search_uri_opener.h
        qprocess_search_settings_opener.cpp
        qprocess_search_settings_opener.h
)

set_target_properties(
    hyprshelld-searchd-gio
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-searchd-gio
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-gio
    PUBLIC
        hyprshelld-searchd-core
    PRIVATE
        hyprshelld-application-gate
        PkgConfig::Gio
)

qt_add_library(
    hyprshelld-searchd-service
    STATIC
        application_favorites_observer.cpp
        application_favorites_observer.h
        filesystem_change_monitor.cpp
        filesystem_change_monitor.h
        filesystem_index_runtime.cpp
        filesystem_index_runtime.h
        filesystem_result_resolver.cpp
        filesystem_result_resolver.h
        search1_dbus_types.h
        search_settings_observer.cpp
        search_settings_observer.h
        search_settings_opener.h
        search_service.cpp
        search_service.h
        search_uri_opener.h
)

set_target_properties(
    hyprshelld-searchd-service
    PROPERTIES
        POSITION_INDEPENDENT_CODE ON
)

target_include_directories(
    hyprshelld-searchd-service
    PUBLIC
        "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(
    hyprshelld-searchd-service
    PUBLIC
        hyprshelld-searchd-core
        Qt6::Core
        Qt6::DBus
)

set(HYPRSHELLD_SEARCH_ADAPTOR_SOURCES)

qt_add_dbus_adaptor(
    HYPRSHELLD_SEARCH_ADAPTOR_SOURCES
    "${PROJECT_SOURCE_DIR}/interfaces/dbus/org.hyprshelld.Search1.xml"
    search_service.h
    HyprShelld::Searchd::SearchService
    search1_adaptor
    Search1Adaptor
)

qt_add_executable(
    hyprshelld-searchd
    main.cpp
    ${HYPRSHELLD_SEARCH_ADAPTOR_SOURCES}
)

target_compile_definitions(
    hyprshelld-searchd
    PRIVATE
        HYPRSHELLD_SETTINGS_EXECUTABLE_PATH="${CMAKE_INSTALL_FULL_BINDIR}/hyprshelld-settings"
)

target_include_directories(
    hyprshelld-searchd
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(
    hyprshelld-searchd
    PRIVATE
        hyprshelld-searchd-gio
        hyprshelld-searchd-service
        hyprshelld-application-gate
        Qt6::Core
        Qt6::DBus
)

install(
    TARGETS hyprshelld-searchd
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)
