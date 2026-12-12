add_executable(hyprshelld-worker-runner runner.c)
target_link_libraries(hyprshelld-worker-runner PRIVATE seccomp)
add_executable(hyprshelld-worker-calculation calculation.c)
# An empty sandbox needs no host loader, libraries or NSS configuration.
target_link_options(hyprshelld-worker-calculation PRIVATE -static)
set_target_properties(hyprshelld-worker-runner hyprshelld-worker-calculation
    PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
