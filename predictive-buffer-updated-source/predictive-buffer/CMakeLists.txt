cmake_minimum_required(VERSION 3.21)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

project(predictivebuffer VERSION 1.2.0)

add_library(${PROJECT_NAME} SHARED
    src/main.cpp
)

if (NOT DEFINED ENV{GEODE_SDK})
    message(FATAL_ERROR "Unable to find Geode SDK! Please define GEODE_SDK environment variable to point to Geode")
else()
    message(STATUS "Found Geode: $ENV{GEODE_SDK}")
endif()

add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)

setup_geode_mod(${PROJECT_NAME})

# With GEODE_DISABLE_CLI_CALLS (no Geode CLI installed), setup_geode_mod stops
# early, so apply the parts it would have done. Packaging is done by tools/package.py.
if (GEODE_DISABLE_CLI_CALLS)
    target_compile_definitions(${PROJECT_NAME} PRIVATE GEODE_MOD_ID="ai.predictivebuffer")
    set_target_properties(${PROJECT_NAME} PROPERTIES PREFIX "" SUFFIX ".dll" OUTPUT_NAME "ai.predictivebuffer")
endif()
