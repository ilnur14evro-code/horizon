cmake_minimum_required(VERSION 3.22)
project(HORIZON VERSION 0.0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(HORIZON_HOST_ONLY "Build the portable engine and its tests only" OFF)
option(HORIZON_VULKAN_VALIDATION "Request Vulkan validation when installed" ON)
set(HORIZON_VULKAN_HEADERS "" CACHE PATH "Directory containing vulkan/vulkan.h on Windows")

function(horizon_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

add_library(horizon_core STATIC engine/engine.cpp)
target_include_directories(horizon_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/engine")
set_target_properties(horizon_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
horizon_warnings(horizon_core)

include(CTest)
if(BUILD_TESTING AND NOT ANDROID)
    add_executable(horizon_core_test tests/engine_smoke.cpp)
    target_link_libraries(horizon_core_test PRIVATE horizon_core)
    horizon_warnings(horizon_core_test)
    add_test(NAME EngineLifecycle COMMAND horizon_core_test)
endif()

if(HORIZON_HOST_ONLY)
    return()
endif()

if(ANDROID)
    if(NOT CMAKE_ANDROID_ARCH_ABI STREQUAL "arm64-v8a")
        message(FATAL_ERROR "HORIZON Android supports arm64-v8a")
    endif()
    add_library(horizon SHARED platform/android.cpp engine/vulkan_renderer.cpp)
    set(horizon_app horizon)
    target_link_libraries(horizon PRIVATE android log dl)
elseif(WIN32)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
       (CMAKE_VS_PLATFORM_NAME AND NOT CMAKE_VS_PLATFORM_NAME STREQUAL "x64") OR
       NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
        message(FATAL_ERROR "Use the MSVC x64 toolchain for HORIZON Windows")
    endif()
    find_path(HORIZON_VULKAN_INCLUDE vulkan/vulkan.h
              HINTS "${HORIZON_VULKAN_HEADERS}" "$ENV{VULKAN_SDK}/Include" REQUIRED)
    add_executable(HORIZON WIN32 platform/windows.cpp platform/windows_version.rc engine/vulkan_renderer.cpp)
    set(horizon_app HORIZON)
    target_compile_definitions(HORIZON PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
                                               _WIN32_WINNT=0x0A00)
    target_include_directories(HORIZON SYSTEM PRIVATE "${HORIZON_VULKAN_INCLUDE}")
    target_link_libraries(HORIZON PRIVATE user32)
else()
    message(FATAL_ERROR "Use -DHORIZON_HOST_ONLY=ON for portable tests on this host")
endif()

target_link_libraries(${horizon_app} PRIVATE horizon_core)
target_compile_definitions(${horizon_app} PRIVATE VK_NO_PROTOTYPES
    $<$<BOOL:${HORIZON_VULKAN_VALIDATION}>:HORIZON_VULKAN_VALIDATION>)
horizon_warnings(${horizon_app})
