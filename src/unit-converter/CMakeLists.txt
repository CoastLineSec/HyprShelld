pkg_check_modules(WorkerSeccomp REQUIRED IMPORTED_TARGET GLOBAL libseccomp)

add_executable(hyprshelld-converter-runner fixed_worker_runner.c)
target_link_libraries(hyprshelld-converter-runner PRIVATE PkgConfig::WorkerSeccomp)
target_compile_definitions(hyprshelld-converter-runner PRIVATE
    HYPRSHELLD_WORKER_PAYLOAD="${CMAKE_INSTALL_FULL_LIBEXECDIR}/hyprshelld/hyprshelld-temperature-convert")

add_executable(hyprshelld-temperature-convert temperature_convert.c)
# The worker root contains no dynamic loader or system libraries.
target_link_options(hyprshelld-temperature-convert PRIVATE -static)
set_target_properties(hyprshelld-converter-runner hyprshelld-temperature-convert
    PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
install(TARGETS hyprshelld-converter-runner hyprshelld-temperature-convert
    RUNTIME DESTINATION "${CMAKE_INSTALL_LIBEXECDIR}/hyprshelld")

if(BUILD_TESTING)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME temperature-conversion COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/temperature_conversion_test.py" "$<TARGET_FILE:hyprshelld-temperature-convert>")
endif()
