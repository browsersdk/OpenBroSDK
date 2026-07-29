if(NOT CMAKE_CONFIGURATION_TYPES)
  get_property(HAVE_MULTI_CONFIG_GENERATOR GLOBAL
               PROPERTY GENERATOR_IS_MULTI_CONFIG)
  if(HAVE_MULTI_CONFIG_GENERATOR)
    set(CMAKE_CONFIGURATION_TYPES
        "Debug;Release"
        CACHE STRING "Available build types" FORCE)
  endif()
endif()

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(default_build_type "Debug")
  message(
    STATUS
      "Setting build type to '${default_build_type}' as none was specified.")
  set(CMAKE_BUILD_TYPE
      "${default_build_type}"
      CACHE STRING "Choose the type of build." FORCE)
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release"
                                               "RelWithDebInfo" "MinSizeRel")
endif()

# NOTE: MSVC is only defined AFTER project() is called.
# This file is included BEFORE project(), so we must detect the Visual Studio
# generator via CMAKE_GENERATOR (which IS available before project()).
if(CMAKE_GENERATOR MATCHES "Visual Studio" OR MSVC)
  # -------------------------------------------------------------------------
  # PDB format: ProgramDatabase (/Zi) only — no EditAndContinue (/ZI).
  # /ZI enables incremental linking which shifts code addresses and is the
  # primary cause of breakpoint drift in the Visual Studio debugger.
  # -------------------------------------------------------------------------
  set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT
      "$<$<CONFIG:Debug,RelWithDebInfo>:ProgramDatabase>"
      CACHE STRING "MSVC debug information format" FORCE)

  # Replace (not append to) the default Debug flags so no stale -g/-O0 leaks in.
  # /Od  – disable optimizations  /Ob0 – disable inlining (prevents drift)
  # /Zi  – ProgramDatabase PDB    /RTC1 – runtime checks
  set(CMAKE_CXX_FLAGS_DEBUG "/Od /Ob0 /Zi /RTC1 /DDEBUG /D_DEBUG" CACHE STRING "" FORCE)
  set(CMAKE_C_FLAGS_DEBUG   "/Od /Ob0 /Zi /RTC1 /DDEBUG /D_DEBUG" CACHE STRING "" FORCE)
  set(CMAKE_CXX_FLAGS_RELEASE "/O2 /DNDEBUG" CACHE STRING "" FORCE)
  set(CMAKE_C_FLAGS_RELEASE   "/O2 /DNDEBUG" CACHE STRING "" FORCE)
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/O2 /Zi /DNDEBUG" CACHE STRING "" FORCE)
  set(CMAKE_C_FLAGS_RELWITHDEBINFO   "/O2 /Zi /DNDEBUG" CACHE STRING "" FORCE)

  # /DEBUG:FULL – full private symbols in PDB
  # /INCREMENTAL:NO – disable incremental linking (prevents address drift)
  set(CMAKE_EXE_LINKER_FLAGS_DEBUG    "/DEBUG:FULL /INCREMENTAL:NO" CACHE STRING "" FORCE)
  set(CMAKE_SHARED_LINKER_FLAGS_DEBUG "/DEBUG:FULL /INCREMENTAL:NO" CACHE STRING "" FORCE)
else()
  # GCC / Clang flags
  set(CMAKE_CXX_FLAGS_DEBUG "-g -O0 -DDEBUG -D_DEBUG")
  set(CMAKE_C_FLAGS_DEBUG   "-g -O0 -DDEBUG -D_DEBUG")
  set(CMAKE_CXX_FLAGS_RELEASE "-O2 -DNDEBUG")
  set(CMAKE_C_FLAGS_RELEASE   "-O2 -DNDEBUG")
  set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g")
  set(CMAKE_CXX_FLAGS_MINSIZEREL "-Os -DNDEBUG")
endif()

option(xsBUILD_PIC "Enable configure position independent code" ON)
if(xsBUILD_PIC)
  set(CMAKE_POSITION_INDEPENDENT_CODE ON)
  set_property(GLOBAL PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()
