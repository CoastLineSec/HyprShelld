add_executable(hyprshelld-worker-runner "${PROJECT_SOURCE_DIR}/src/unit-converter/fixed_worker_runner.c")
target_link_libraries(hyprshelld-worker-runner PRIVATE PkgConfig::WorkerSeccomp)
target_compile_definitions(hyprshelld-worker-runner PRIVATE
    HYPRSHELLD_WORKER_PAYLOAD="/usr/lib/hyprshelld/qualification/hyprshelld-worker-calculation")
add_executable(hyprshelld-worker-calculation calculation.c)
# An empty sandbox needs no host loader, libraries or NSS configuration.
target_link_options(hyprshelld-worker-calculation PRIVATE -static)
set_target_properties(hyprshelld-worker-runner hyprshelld-worker-calculation
    PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
