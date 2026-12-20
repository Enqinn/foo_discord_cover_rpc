cmake_minimum_required(VERSION 3.22)
project(foo_discord_cover_rpc VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(BUILD_TESTING "Build SDK-free core unit tests" ON)
set(FB2K_SDK_DIR "" CACHE PATH "Path to extracted foobar2000 SDK directory (Windows only)")

if(MSVC)
    # Match foobar2000 v2 SDK dynamic CRT (/MD for Release, /MDd for Debug)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# ---------------------------------------------------------------------------
# 1. Cross-platform Core Library (SDK-free, testable on Linux/macOS/Windows)
# ---------------------------------------------------------------------------
add_library(foo_discord_cover_rpc_core STATIC
    src/core/json_util.cpp
    src/core/discord_protocol.cpp
    src/core/multipart.cpp
    src/core/cover_cache.cpp
    src/core/cover_resolver.cpp
)

target_include_directories(foo_discord_cover_rpc_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(MSVC)
    target_compile_options(foo_discord_cover_rpc_core PRIVATE /W4 /utf-8 /EHsc)
else()
    target_compile_options(foo_discord_cover_rpc_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# 2. Unit Tests
# ---------------------------------------------------------------------------
if(BUILD_TESTING)
    enable_testing()
    add_executable(foo_discord_cover_rpc_tests
        tests/test_core.cpp
    )
    target_link_libraries(foo_discord_cover_rpc_tests PRIVATE foo_discord_cover_rpc_core)
    add_test(NAME core_tests COMMAND foo_discord_cover_rpc_tests)
endif()

# ---------------------------------------------------------------------------
# 3. Native Windows foobar2000 Component DLL (requires MSVC + foobar2000 SDK)
# ---------------------------------------------------------------------------
if(WIN32 AND FB2K_SDK_DIR)
    if(NOT EXISTS "${FB2K_SDK_DIR}/foobar2000/SDK/foobar2000.h")
        message(FATAL_ERROR "FB2K_SDK_DIR does not contain foobar2000/SDK/foobar2000.h: ${FB2K_SDK_DIR}")
    endif()

    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(FB2K_ARCH_DIR "x64")
        set(FB2K_SHARED_LIB_NAMES shared-x64 shared)
    else()
        set(FB2K_ARCH_DIR "Win32")
        set(FB2K_SHARED_LIB_NAMES shared-Win32 shared)
    endif()

    # Search for prebuilt SDK static libraries (produced by building SDK .vcxproj files)
    set(FB2K_LIB_SEARCH_PATHS
        "${FB2K_SDK_DIR}/build/${FB2K_ARCH_DIR}/Release"
        "${FB2K_SDK_DIR}/foobar2000/SDK/${FB2K_ARCH_DIR}/Release"
        "${FB2K_SDK_DIR}/foobar2000/SDK/Release"
        "${FB2K_SDK_DIR}/pfc/${FB2K_ARCH_DIR}/Release"
        "${FB2K_SDK_DIR}/pfc/Release"
        "${FB2K_SDK_DIR}/foobar2000/foobar2000_component_client/${FB2K_ARCH_DIR}/Release"
        "${FB2K_SDK_DIR}/foobar2000/foobar2000_component_client/Release"
        "${FB2K_SDK_DIR}/foobar2000/shared"
        "${FB2K_SDK_DIR}/foobar2000/shared/${FB2K_ARCH_DIR}"
    )

    find_library(FB2K_SDK_LIB NAMES foobar2000_SDK PATHS ${FB2K_LIB_SEARCH_PATHS} NO_DEFAULT_PATH)
    find_library(FB2K_PFC_LIB NAMES pfc PATHS ${FB2K_LIB_SEARCH_PATHS} NO_DEFAULT_PATH)
    find_library(FB2K_CLIENT_LIB NAMES foobar2000_component_client PATHS ${FB2K_LIB_SEARCH_PATHS} NO_DEFAULT_PATH)
    find_library(FB2K_SHARED_LIB NAMES ${FB2K_SHARED_LIB_NAMES} PATHS ${FB2K_LIB_SEARCH_PATHS} NO_DEFAULT_PATH)

    foreach(_lib_var FB2K_SDK_LIB FB2K_PFC_LIB FB2K_CLIENT_LIB FB2K_SHARED_LIB)
        if(NOT ${_lib_var})
            message(FATAL_ERROR "Missing required foobar2000 SDK library: ${_lib_var}. Build the SDK projects first (see README.md).")
        endif()
    endforeach()

    add_library(foo_discord_cover_rpc SHARED
        src/win/win_http_client.cpp
        src/win/discord_ipc_win.cpp
        src/fb2k/component.cpp
    )

    set_target_properties(foo_discord_cover_rpc PROPERTIES
        PREFIX ""
        OUTPUT_NAME "foo_discord_cover_rpc"
    )

    target_include_directories(foo_discord_cover_rpc PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${FB2K_SDK_DIR}
        ${FB2K_SDK_DIR}/foobar2000
    )

    target_compile_definitions(foo_discord_cover_rpc PRIVATE
        UNICODE
        _UNICODE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )

    target_compile_options(foo_discord_cover_rpc PRIVATE /W3 /utf-8 /EHsc)

    target_link_libraries(foo_discord_cover_rpc PRIVATE
        foo_discord_cover_rpc_core
        ${FB2K_CLIENT_LIB}
        ${FB2K_SDK_LIB}
        ${FB2K_PFC_LIB}
        ${FB2K_SHARED_LIB}
        winhttp
        shlwapi
    )
endif()
