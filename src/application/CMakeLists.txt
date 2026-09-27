qt_add_library(hyprshelld-application-gate STATIC
    first_party_application_gate.cpp first_party_application_gate.h)
target_include_directories(hyprshelld-application-gate PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-application-gate PUBLIC Qt6::Core Qt6::DBus hyprshelld-component-core)
