# Host tests for the code shared by both versions. From the repository root:
#   cmake -S common/test -B build/common-test && cmake --build build/common-test && ctest --test-dir build/common-test --output-on-failure
cmake_minimum_required(VERSION 3.22)
project(flexifi_common_tests CXX)

set(CMAKE_CXX_STANDARD 11)  # the oldest one the Arduino library supports
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
enable_testing()

add_executable(common_test common_test.cpp
    ../flexifi/html.cpp ../flexifi/parameter.cpp ../flexifi/password.cpp)
target_include_directories(common_test PRIVATE ..)
target_compile_options(common_test PRIVATE -Wall -Wextra -Werror -fsanitize=address,undefined)
target_link_options(common_test PRIVATE -fsanitize=address,undefined)
add_test(NAME common COMMAND common_test)
