idf_component_register(
    SRCS "main.cpp" "ethernet.c" "../../../src/slmp_minimal.cpp" "../../../src/slmp_error_codes.cpp"
    INCLUDE_DIRS "." "../../../src"
    REQUIRES esp_eth esp_netif esp_event esp_timer lwip)
set_target_properties(${COMPONENT_LIB} PROPERTIES
    CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON CXX_EXTENSIONS OFF)
# ESP-IDF headers themselves use GNU extensions; the library's host checks remain pedantic.
target_compile_options(${COMPONENT_LIB} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-std=c++17>")
