cmake_minimum_required(VERSION 3.20)

project(slmp_connect_cpp_minimal VERSION 5.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SLMP_BUILD_TESTS "Build the host test executable" ON)
option(SLMP_BUILD_EXAMPLES "Build compile-checked host examples" ON)
option(SLMP_BUILD_HEADER_CONFORMANCE "Compile every public header in a standalone translation unit" ON)

function(slmp_require_strict_cxx17 target)
    set_property(TARGET ${target} PROPERTY CXX_STANDARD 17)
    set_property(TARGET ${target} PROPERTY CXX_STANDARD_REQUIRED ON)
    set_property(TARGET ${target} PROPERTY CXX_EXTENSIONS OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE /permissive- /Zc:__cplusplus)
    else()
        target_compile_options(${target} PRIVATE -pedantic-errors)
    endif()
endfunction()

add_library(slmp_connect_cpp_minimal STATIC
    src/slmp_minimal.cpp
    src/slmp_error_codes.cpp
    src/slmp_high_level.cpp
)
target_include_directories(slmp_connect_cpp_minimal PUBLIC src)
target_compile_features(slmp_connect_cpp_minimal PUBLIC cxx_std_17)
slmp_require_strict_cxx17(slmp_connect_cpp_minimal)

if(SLMP_BUILD_TESTS)
    enable_testing()
    add_executable(slmp_minimal_tests tests/slmp_minimal_tests.cpp)
    target_link_libraries(slmp_minimal_tests PRIVATE slmp_connect_cpp_minimal)
    slmp_require_strict_cxx17(slmp_minimal_tests)
    add_test(NAME slmp_minimal_tests COMMAND slmp_minimal_tests)
    set_tests_properties(slmp_minimal_tests PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(slmp_esp_idf_transport_tests tests/esp_idf_tcp_transport_tests.cpp)
    target_include_directories(slmp_esp_idf_transport_tests PRIVATE tests/esp_idf_stubs src)
    slmp_require_strict_cxx17(slmp_esp_idf_transport_tests)
    add_test(NAME slmp_esp_idf_transport_tests COMMAND slmp_esp_idf_transport_tests)
endif()

if(SLMP_BUILD_EXAMPLES)
    add_executable(slmp_high_level_snapshot examples/high_level_snapshot/high_level_snapshot.cpp)
    target_link_libraries(slmp_high_level_snapshot PRIVATE slmp_connect_cpp_minimal)
    slmp_require_strict_cxx17(slmp_high_level_snapshot)
endif()

if(SLMP_BUILD_HEADER_CONFORMANCE)
    foreach(header_test IN ITEMS
        header_slmp_minimal_cxx17
        header_slmp_high_level_cxx17
        header_slmp_error_codes_cxx17
        header_slmp_utility_cxx17
        header_slmp_arduino_transport_cxx17
    )
        add_library(${header_test} OBJECT tests/${header_test}.cpp)
        target_include_directories(${header_test} PRIVATE src tests/arduino_stubs)
        slmp_require_strict_cxx17(${header_test})
    endforeach()
endif()
