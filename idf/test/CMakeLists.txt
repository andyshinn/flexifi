# Host tests for the ESP-IDF component. From the repository root:
#   cmake -S idf/test -B build/idf-test && cmake --build build/idf-test && ctest --test-dir build/idf-test --output-on-failure
cmake_minimum_required(VERSION 3.22)
project(flexifi_host_tests CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()

set(core ${CMAKE_CURRENT_SOURCE_DIR}/../src/core.cpp CACHE FILEPATH "core.cpp to test")
add_executable(flexifi_test
    flexifi_test.cpp ${core} ../src/network_store.cpp ../src/parameter_store.cpp
    ../src/text.cpp
    ../../common/flexifi/html.cpp ../../common/flexifi/parameter.cpp
    ../../common/flexifi/password.cpp)
target_include_directories(flexifi_test PRIVATE fake ../include ../src ../../common)
target_compile_definitions(flexifi_test PRIVATE CONFIG_FLEXIFI_BUILTIN_PAGES=1)
target_compile_options(flexifi_test PRIVATE
    -Wall -Wextra -Wno-missing-field-initializers -Werror -fsanitize=address,undefined)
target_link_options(flexifi_test PRIVATE -fsanitize=address,undefined)
add_test(NAME flexifi COMMAND flexifi_test)

# Page serving, with and without the built-in pages.
foreach(pages 1 0)
    set(test page_test_${pages})
    add_executable(${test}
        page_test.cpp ${core} ../src/network_store.cpp ../src/parameter_store.cpp
        ../src/portal_http.cpp ../src/text.cpp
        ../../common/flexifi/html.cpp ../../common/flexifi/parameter.cpp
        ../../common/flexifi/password.cpp)
    target_include_directories(${test} PRIVATE fake_http fake ../include ../src ../../common)
    target_compile_definitions(${test} PRIVATE
        CONFIG_FLEXIFI_BUILTIN_PAGES=${pages} WEB_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../web")
    target_compile_options(${test} PRIVATE
        -Wall -Wextra -Wno-missing-field-initializers -Werror -fsanitize=address,undefined)
    target_link_options(${test} PRIVATE -fsanitize=address,undefined)
    add_test(NAME ${test} COMMAND ${test})
endforeach()
