qt_add_library(hyprshelld-color-core STATIC color_core.cpp color_core.h)
set_target_properties(hyprshelld-color-core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(hyprshelld-color-core PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(hyprshelld-color-core PUBLIC Qt6::Core)
