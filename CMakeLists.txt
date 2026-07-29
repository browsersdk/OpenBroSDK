# BroSTU root build configuration.

cmake_minimum_required(VERSION 3.16)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(POLICY CMP0141)
  cmake_policy(SET CMP0141 NEW)
  # CMAKE_MSVC_DEBUG_INFORMATION_FORMAT is managed exclusively in
  # build/cmake/build_type.cmake to avoid conflicts between EditAndContinue
  # (/ZI) and ProgramDatabase (/Zi).
endif()
if(POLICY CMP0091)
  cmake_policy(SET CMP0091 NEW)
endif()
set(xsSOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(xs3RDPARTY_DIR ${xsSOURCE_DIR}/3rdparty)
set(xsOUTPUT_DIR ${xsSOURCE_DIR}/out)
set(xsBIN_DIR ${xsSOURCE_DIR}/bin)
set(xsBUILD_DIR ${xsSOURCE_DIR}/build)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  if(NOT DEFINED VCPKG_OVERLAY_TRIPLETS OR "${VCPKG_OVERLAY_TRIPLETS}"
                                            STREQUAL "")
    set(VCPKG_OVERLAY_TRIPLETS
        "${xsBUILD_DIR}/vcpkg-triplets"
        CACHE STRING "vcpkg overlay triplets" FORCE)
  endif()
  if(NOT DEFINED VCPKG_TARGET_TRIPLET OR "${VCPKG_TARGET_TRIPLET}" STREQUAL
                                         "")
    set(_xs_macos_vcpkg_archs "${CMAKE_OSX_ARCHITECTURES}")
    if("${_xs_macos_vcpkg_archs}" STREQUAL "")
      set(_xs_macos_vcpkg_archs "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    endif()
    if("${_xs_macos_vcpkg_archs}" MATCHES "arm64")
      set(VCPKG_TARGET_TRIPLET
          "arm64-osx-macos11"
          CACHE STRING "vcpkg target triplet" FORCE)
    else()
      set(VCPKG_TARGET_TRIPLET
          "x64-osx-macos1015"
          CACHE STRING "vcpkg target triplet" FORCE)
    endif()
  endif()
endif()
# project() MUST be called before any include() that uses MSVC/compiler
# variables. Calling it early lets CMake detect the compiler so if(MSVC) works
# correctly in all subsequently included cmake files.
set(CMAKE_EXPORT_COMPILE_COMMANDS
    ON
    CACHE BOOL "enable output - clangd compile commands" FORCE)
# Ensure any toolchain/compiler selections are applied before project()
include(build/cmake/toolchain.cmake)
if(CMAKE_GENERATOR MATCHES "Visual Studio"
   AND VCPKG_TARGET_TRIPLET MATCHES "windows-static$")
  set(CMAKE_MSVC_RUNTIME_LIBRARY
      "MultiThreaded$<$<CONFIG:Debug>:Debug>"
      CACHE STRING "MSVC runtime library" FORCE)
endif()
project(BroSTU VERSION 1.0.0)

include(build/cmake/policies.cmake)
include(build/cmake/modules/message.cmake)
include(build/cmake/build_type.cmake)
include(build/cmake/modules/global.cmake)

if(APPLE)
  # Apple ld already ignores duplicate archives emitted by transitive static
  # dependencies; avoid reporting those harmless duplicates as warnings.
  add_link_options("LINKER:-no_warn_duplicate_libraries")
endif()

if("${CMAKE_BUILD_TYPE}" STREQUAL "")
  set(CMAKE_BUILD_TYPE
      "Debug"
      CACHE STRING "Choose the type of build." FORCE)
endif()

if(MSVC)
  if(CMAKE_GENERATOR MATCHES "Visual Studio")
    set(_xs_visual_studio_startup_project brostu)
  endif()

  # target_compile_options(chromium_base PRIVATE
  # $<$<CXX_COMPILER_ID:MSVC>:/std:c++latest> $<$<CXX_COMPILER_ID:MSVC>:/Zi>
  # $<$<CXX_COMPILER_ID:MSVC>:/Zc:preprocessor>
  # $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-std=c++20>
  # $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-g> )

  # /Zi (ProgramDatabase) is set per-config in build/cmake/build_type.cmake via
  # CMAKE_MSVC_DEBUG_INFORMATION_FORMAT to guarantee consistent PDB generation.
  # Do NOT add /Zi or /ZI here to avoid symbol offset mismatches (breakpoint
  # drift). Use literal MSVC flags directly (no generator expressions) to
  # prevent GCC/Clang flags like -g/-O0 from leaking into cl.exe invocations
  # (D9002 warning).
  add_compile_options(/std:c++latest /Zc:preprocessor)

else()
  # GCC / Clang: -g is only needed here; debug info flags are in
  # CMAKE_CXX_FLAGS_DEBUG
  add_compile_options(-std=c++20)
endif()

if(MSVC)
  add_compile_options("/utf-8")
else()
  add_compile_options(-finput-charset=UTF-8)
endif()

include(build/cmake/main.cmake)

if(MSVC
   AND CMAKE_GENERATOR MATCHES "Visual Studio"
   AND DEFINED _xs_visual_studio_startup_project)
  if(TARGET ${_xs_visual_studio_startup_project})
    set_property(
      DIRECTORY ${CMAKE_SOURCE_DIR}
      PROPERTY VS_STARTUP_PROJECT ${_xs_visual_studio_startup_project})
  endif()
endif()

add_definitions(-DUNICODE -D_UNICODE)
set(CMAKE_CONFIGURATION_TYPES
    "Debug;Release;"
    CACHE STRING "info" FORCE)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "CMakeTargets")

gfn_message_info("CMAKE_C_COMPILER=${CMAKE_C_COMPILER}")
gfn_message_info("CMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}")
gfn_message_info("CMAKE_SYSTEM_NAME=${CMAKE_SYSTEM_NAME}")
gfn_message_info("CMAKE_BUILD_TYPE=${CMAKE_BUILD_TYPE}")
gfn_message_info("CMAKE_CXX_STANDARD=${CMAKE_CXX_STANDARD}")
