cmake_minimum_required(VERSION 3.22.1)
project(syncsonic_jni LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SYNCSONIC_BUILD_CORE_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../../../../core ${CMAKE_CURRENT_BINARY_DIR}/core_build)

add_library(syncsonic_jni SHARED
    syncsonic_jni.cpp
)

target_link_libraries(syncsonic_jni
    syncsonic_core
    log
)
