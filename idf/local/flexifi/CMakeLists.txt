# ESP-IDF names a component after its folder. This one has the right name whatever the checkout is
# called, and builds the component at the root of the repository.
get_filename_component(COMPONENT_DIR "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
if(CMAKE_BUILD_EARLY_EXPANSION)
    include("${COMPONENT_DIR}/CMakeLists.txt")  # script mode, which has no add_subdirectory()
else()
    add_subdirectory("${COMPONENT_DIR}" component)
endif()
