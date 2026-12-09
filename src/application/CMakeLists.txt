qt_add_library(hyprshelld-application-gate STATIC
    first_party_application_gate.cpp first_party_application_gate.h)
set_target_properties(hyprshelld-application-gate PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-application-gate PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-application-gate PUBLIC Qt6::Core Qt6::DBus hyprshelld-component-core)

qt_add_library(hyprshelld-application-lifecycle STATIC
    first_party_application_lifecycle.cpp first_party_application_lifecycle.h)
target_include_directories(hyprshelld-application-lifecycle PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-application-lifecycle PUBLIC
    hyprshelld-application-gate Qt6::Core Qt6::DBus Qt6::Gui)
