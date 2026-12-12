pkg_check_modules(NetworkGio REQUIRED IMPORTED_TARGET GLOBAL gio-2.0)
qt_add_executable(hyprshelld-nm-profile nm_profile.cpp nm_ip_fields.cpp nm_ip_fields.h)
target_link_libraries(hyprshelld-nm-profile PRIVATE Qt6::Core Qt6::Network PkgConfig::NetworkGio)
install(TARGETS hyprshelld-nm-profile RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
install(PROGRAMS hyprshelld-network-profile hyprshelld-iwd-enroll DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

configure_file(org.hyprshelld.network-enroll.policy.in org.hyprshelld.network-enroll.policy @ONLY)
configure_file(org.hyprshelld.network.policy.in org.hyprshelld.network.policy @ONLY)
configure_file(org.hyprshelld.nm-profile.policy.in org.hyprshelld.nm-profile.policy @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/org.hyprshelld.network-enroll.policy"
              "${CMAKE_CURRENT_BINARY_DIR}/org.hyprshelld.network.policy"
              "${CMAKE_CURRENT_BINARY_DIR}/org.hyprshelld.nm-profile.policy"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions")
configure_file(hyprshelld-nm-preview@.service.in hyprshelld-nm-preview@.service @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/hyprshelld-nm-preview@.service"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/systemd/system")

pkg_check_modules(NetworkLibNl REQUIRED IMPORTED_TARGET libnl-genl-3.0)
add_executable(hyprshelld-ap-isolate ap_isolate.c)
target_link_libraries(hyprshelld-ap-isolate PRIVATE PkgConfig::NetworkLibNl)
install(TARGETS hyprshelld-ap-isolate RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
install(PROGRAMS hyprshelld-network-sharing DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
install(DIRECTORY sharing/ DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld/sharing" FILES_MATCHING PATTERN "*.py")
configure_file(org.hyprshelld.network-sharing.policy.in org.hyprshelld.network-sharing.policy @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/org.hyprshelld.network-sharing.policy" DESTINATION "${CMAKE_INSTALL_DATADIR}/polkit-1/actions")
configure_file(hyprshelld-network-sharing@.service.in hyprshelld-network-sharing@.service @ONLY)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/hyprshelld-network-sharing@.service" DESTINATION "${CMAKE_INSTALL_LIBDIR}/systemd/system")

qt_add_library(hyprshelld-network-metrics STATIC
    metrics/network_sample_source.cpp metrics/network_sample_source.h
    metrics/network_usage_store.cpp metrics/network_usage_store.h)
set_target_properties(hyprshelld-network-metrics PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-network-metrics PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/metrics")
target_link_libraries(hyprshelld-network-metrics PUBLIC Qt6::Core Qt6::Network PRIVATE SQLite3::SQLite3)
qt_add_executable(hyprshelld-network-usage metrics/usage_main.cpp)
target_link_libraries(hyprshelld-network-usage PRIVATE hyprshelld-network-metrics)
install(TARGETS hyprshelld-network-usage RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")
