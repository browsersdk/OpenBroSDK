set(xsSYSTEM_NAME "Unknown System")
set(xsSYSTYPE_WINDOWS OFF)
set(xsSYSTYPE_LINUX OFF)
set(xsSYSTYPE_APPLE OFF)
if (WIN32)
    set(xsSYSTYPE_WINDOWS ON)
    set(xsSYSTEM_NAME "Windows")
    add_definitions(-DUNICODE -D_UNICODE)
    if ((DEFINED CMAKE_GENERATOR AND CMAKE_GENERATOR MATCHES "Visual Studio")
            OR MSVC)
        message(
                STATUS
                "Visual Studio generator or MSVC detected ('${CMAKE_GENERATOR}'). Skipping MSYS2/clang overrides."
        )
    else ()
        set(xsMSYS2_DIR "c:/msys64")
        set(MSYS2_CLANG64_DIR ${xsMSYS2_DIR}/clang64)
        set(MSYS2_MINGW64_DIR ${xsMSYS2_DIR}/mingw64)
        set(MSYS2_MINGW32_DIR ${xsMSYS2_DIR}/mingw32)
        set(CMAKE_C_COMPILER ${MSYS2_CLANG64_DIR}/bin/clang.exe)
        set(CMAKE_CXX_COMPILER ${MSYS2_CLANG64_DIR}/bin/clang++.exe)
    endif ()
elseif (APPLE)
    set(xsSYSTYPE_APPLE ON)
    # CMake expects the system name "Darwin" on Apple platforms so that the
    # `APPLE` variable and platform detection work correctly. Use Darwin here
    # rather than the more human-friendly "macOS" string.
    set(xsSYSTEM_NAME "Darwin")
    # Do not call enable_language(OBJC) here because this toolchain file may
    # be included before `project()` is invoked by the top-level CMakeLists.
    # Calling `enable_language()` prior to `project()` emits a developer
    # warning. Enable Objective-C in the project() call or later if required.
    # Prefer Homebrew LLVM when it is installed, but fall back to the Apple
    # toolchain on fresh macOS machines where only Command Line Tools exist.
    find_program(
            _xs_macos_clang
            NAMES clang
            PATHS /opt/homebrew/opt/llvm/bin
                  /usr/local/opt/llvm/bin
                  /Library/Developer/CommandLineTools/usr/bin
                  /usr/bin
            NO_DEFAULT_PATH)
    find_program(
            _xs_macos_clangxx
            NAMES clang++
            PATHS /opt/homebrew/opt/llvm/bin
                  /usr/local/opt/llvm/bin
                  /Library/Developer/CommandLineTools/usr/bin
                  /usr/bin
            NO_DEFAULT_PATH)
    if (NOT _xs_macos_clang OR NOT _xs_macos_clangxx)
        message(FATAL_ERROR "Unable to find clang/clang++ on macOS. Install Xcode Command Line Tools or Homebrew llvm.")
    endif ()
    set(CMAKE_C_COMPILER "${_xs_macos_clang}")
    set(CMAKE_CXX_COMPILER "${_xs_macos_clangxx}")
    # Keep deployment target configurable. Apple Silicon cannot run below
    # macOS 11.0, while Intel-only builds can keep a lower default target.
    #######################################################################
    set(_xs_macos_archs "${CMAKE_OSX_ARCHITECTURES}")
    if ("${_xs_macos_archs}" STREQUAL "")
        set(_xs_macos_archs "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    endif ()
    set(_xs_macos_default_deployment_target "11.0")
    if (_xs_macos_archs MATCHES "x86_64" AND NOT _xs_macos_archs MATCHES "arm64")
        set(_xs_macos_default_deployment_target "10.15")
    endif ()
    if (NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET OR "${CMAKE_OSX_DEPLOYMENT_TARGET}" STREQUAL "")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "${_xs_macos_default_deployment_target}" CACHE STRING "Minimum macOS deployment target")
    endif ()
    set(_xs_macos_min "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if (_xs_macos_archs MATCHES "arm64" AND _xs_macos_min VERSION_LESS "11.0")
        message(WARNING "arm64 build does not support macOS < 11.0. Overriding CMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET} -> 11.0")
        set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS deployment target" FORCE)
    endif ()
    #######################################################################
    # Use Apple's ar/ranlib so static archives are Mach-O compatible for ld64.
    set(CMAKE_AR /usr/bin/ar)
    set(CMAKE_RANLIB /usr/bin/ranlib)
elseif (UNIX)
    set(xsSYSTYPE_LINUX ON)
    set(xsSYSTEM_NAME "Linux")
    set(CMAKE_C_COMPILER clang)
    set(CMAKE_CXX_COMPILER clang++)
    find_program(
            _xs_clang_scan_deps
            NAMES clang-scan-deps clang-scan-deps-20 clang-scan-deps-19
                  clang-scan-deps-18 clang-scan-deps-17 clang-scan-deps-16
                  clang-scan-deps-15 clang-scan-deps-14)
    if (_xs_clang_scan_deps)
        set(CMAKE_C_COMPILER_CLANG_SCAN_DEPS
                "${_xs_clang_scan_deps}"
                CACHE FILEPATH "Path to clang-scan-deps" FORCE)
        set(CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS
                "${_xs_clang_scan_deps}"
                CACHE FILEPATH "Path to clang-scan-deps" FORCE)
    endif ()
    # set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -static") set(CMAKE_C_FLAGS
    # "${CMAKE_C_FLAGS} -static") set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}
    # -static-libstdc++ -static-libgcc")
else ()
    message(FATAL_ERROR "Unknown System")
endif ()

if ("${CMAKE_SYSTEM_NAME}" STREQUAL "")
    set(CMAKE_SYSTEM_NAME ${xsSYSTEM_NAME})
endif ()
