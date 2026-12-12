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
