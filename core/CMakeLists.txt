cmake_minimum_required(VERSION 3.20)
project(syncsonic_core LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(syncsonic_core STATIC
    src/codec.cpp
    src/dsp.cpp
    src/calibrator.cpp
    src/jitter_buffer.cpp
)

target_include_directories(syncsonic_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

if(WIN32)
    target_compile_definitions(syncsonic_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

option(SYNCSONIC_BUILD_CORE_TESTS "Build core unit tests" ON)
if(SYNCSONIC_BUILD_CORE_TESTS)
    enable_testing()
    add_executable(test_syncsonic_core tests/test_core.cpp)
    target_link_libraries(test_syncsonic_core PRIVATE syncsonic_core)
    add_test(NAME SyncSonicCoreTests COMMAND test_syncsonic_core)
endif()
