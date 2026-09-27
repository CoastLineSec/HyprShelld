pkg_get_variable(eds_credential_module_dir libedataserver-1.2 credentialmoduledir)
if(NOT IS_ABSOLUTE "${eds_credential_module_dir}")
    message(FATAL_ERROR "EDS must report its absolute credential module directory")
endif()
set(HYPRSHELLD_EDS_CREDENTIAL_MODULE_DIR "${eds_credential_module_dir}" CACHE PATH
    "Credential module directory of the target Evolution Data Server installation")
add_library(hyprshelld-eds-credentials MODULE credentials_module.cpp)
target_link_libraries(hyprshelld-eds-credentials PRIVATE PkgConfig::CALENDAR_EDS)
set_target_properties(hyprshelld-eds-credentials PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF
    OUTPUT_NAME "hyprshelld-credentials")
install(TARGETS hyprshelld-eds-credentials LIBRARY DESTINATION "${HYPRSHELLD_EDS_CREDENTIAL_MODULE_DIR}")
