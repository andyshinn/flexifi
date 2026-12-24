cmake_minimum_required(VERSION 3.22)

# This repository is the component, so its folder must be named "flexifi".
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../..")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(flexifi_basic)
