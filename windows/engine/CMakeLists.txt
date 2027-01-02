cmake_minimum_required(VERSION 3.20)
project(syncsonic_windows_engine LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Build shared core if configured standalone
if(NOT TARGET syncsonic_core)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../core ${CMAKE_CURRENT_BINARY_DIR}/core_build)
endif()

add_library(syncsonic_win_static STATIC
    src/wasapi_engine.cpp
    src/network_host.cpp
    src/media_player.cpp
)
target_include_directories(syncsonic_win_static PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(syncsonic_win_static PUBLIC
    syncsonic_core
    ole32
    avrt
    ws2_32
    iphlpapi
    winmm
    uuid
    mfplat
    mfreadwrite
    mfuuid
    propsys
)

add_library(syncsonic_engine SHARED
    src/syncsonic_c_api.cpp
    src/syncsonic_engine.rc
)
target_compile_definitions(syncsonic_engine PRIVATE SYNCSONIC_ENGINE_EXPORTS)
target_include_directories(syncsonic_engine PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(syncsonic_engine PRIVATE
    syncsonic_win_static
    syncsonic_core
)
if(MINGW)
    target_link_options(syncsonic_engine PRIVATE -static -static-libgcc -static-libstdc++)
endif()
# Prevent lib prefix on MinGW so DLL is syncsonic_engine.dll
set_target_properties(syncsonic_engine PROPERTIES PREFIX "")

add_executable(syncsonic_cli src/main_cli.cpp)
target_link_libraries(syncsonic_cli PRIVATE syncsonic_engine syncsonic_core)

enable_testing()
add_executable(test_windows_engine tests/test_windows_engine.cpp)
target_link_libraries(test_windows_engine PRIVATE syncsonic_engine syncsonic_win_static syncsonic_core)
add_test(NAME SyncSonicWindowsEngineTests COMMAND test_windows_engine)
