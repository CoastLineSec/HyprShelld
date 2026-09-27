find_package(OpenSSL 3.0 REQUIRED COMPONENTS Crypto)

add_library(hyprshelld-jwt-cpp INTERFACE)
target_include_directories(hyprshelld-jwt-cpp SYSTEM INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(hyprshelld-jwt-cpp INTERFACE OpenSSL::Crypto)
