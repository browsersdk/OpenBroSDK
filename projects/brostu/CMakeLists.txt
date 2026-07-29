cmake_minimum_required(VERSION 3.16)
project(brostu LANGUAGES CXX)

if(APPLE)
  enable_language(OBJCXX)
endif()

set(BROSTU_LANGUAGE
    "zh-CN"
    CACHE STRING "BroSTU UI language: zh-CN, zh-TW, or en-US")
set_property(CACHE BROSTU_LANGUAGE PROPERTY STRINGS zh-CN zh-TW en-US)
if(BROSTU_LANGUAGE STREQUAL "zh-CN")
  set(BROSTU_LANGUAGE_DEFINITION "BROSTU_LANGUAGE=BROSTU_LANGUAGE_ZH_CN")
elseif(BROSTU_LANGUAGE STREQUAL "zh-TW")
  set(BROSTU_LANGUAGE_DEFINITION "BROSTU_LANGUAGE=BROSTU_LANGUAGE_ZH_TW")
elseif(BROSTU_LANGUAGE STREQUAL "en-US")
  set(BROSTU_LANGUAGE_DEFINITION "BROSTU_LANGUAGE=BROSTU_LANGUAGE_EN_US")
else()
  message(FATAL_ERROR "Unsupported BROSTU_LANGUAGE: ${BROSTU_LANGUAGE}")
endif()

set(BROSTU_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen")
set(BROSTU_RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/res")
set(BROSTU_LOCALIZATION_JSON "${BROSTU_RESOURCE_DIR}/localization.json")
set(BROSTU_LOCALIZATION_HEADER "${BROSTU_GENERATED_DIR}/localization.hpp")
set(BROSTU_LOCALIZATION_GENERATOR
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_localization_header.py")
set(BROSTU_EMBED_RES_SCRIPT "${CMAKE_SOURCE_DIR}/build/tools/embed_res.py")
set(BROSTU_RESOURCE_BUNDLE_HEADER "${BROSTU_GENERATED_DIR}/res_embed_all.h")
set(BROSTU_RESOURCE_BUNDLE_SOURCE "${BROSTU_GENERATED_DIR}/res_embed_all.cc")
set(BROSTU_RESOURCE_BUNDLE_DEPFILE "${BROSTU_GENERATED_DIR}/res_embed_all.d")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(unofficial-sqlite3 CONFIG REQUIRED)
file(MAKE_DIRECTORY "${BROSTU_GENERATED_DIR}")

execute_process(
  COMMAND "${Python3_EXECUTABLE}" "${BROSTU_LOCALIZATION_GENERATOR}"
          --input "${BROSTU_LOCALIZATION_JSON}"
          --output "${BROSTU_LOCALIZATION_HEADER}"
  RESULT_VARIABLE BROSTU_LOCALIZATION_RESULT
  ERROR_VARIABLE BROSTU_LOCALIZATION_ERROR)
if(NOT BROSTU_LOCALIZATION_RESULT EQUAL 0)
  message(FATAL_ERROR
          "Failed to generate BroSTU localization header:\n${BROSTU_LOCALIZATION_ERROR}")
endif()

file(GLOB_RECURSE BROSTU_RESOURCE_FILES CONFIGURE_DEPENDS
     "${BROSTU_RESOURCE_DIR}/*")
add_custom_command(
  OUTPUT "${BROSTU_RESOURCE_BUNDLE_HEADER}"
         "${BROSTU_RESOURCE_BUNDLE_SOURCE}"
         "${BROSTU_RESOURCE_BUNDLE_DEPFILE}"
  COMMAND
    "${Python3_EXECUTABLE}" "${BROSTU_EMBED_RES_SCRIPT}"
    --src-dir "${BROSTU_RESOURCE_DIR}"
    --out-h "${BROSTU_RESOURCE_BUNDLE_HEADER}"
    --out-cc "${BROSTU_RESOURCE_BUNDLE_SOURCE}"
    --depfile "${BROSTU_RESOURCE_BUNDLE_DEPFILE}"
    --build-dir "${BROSTU_GENERATED_DIR}"
    --exts "json,xml,js,html,png,ico,icns,svg"
    --gn-prefix "//brostu/res"
    --namespace "brostu::embedded_resources"
    --path-marker "brostu/res/"
  DEPENDS ${BROSTU_RESOURCE_FILES} "${BROSTU_EMBED_RES_SCRIPT}"
  COMMENT "Generating BroSTU embedded resources"
  VERBATIM)
add_custom_target(brostu_resources ALL
  DEPENDS "${BROSTU_RESOURCE_BUNDLE_HEADER}"
          "${BROSTU_RESOURCE_BUNDLE_SOURCE}")
set_target_properties(brostu_resources PROPERTIES FOLDER "projects")
set_source_files_properties(
  "${BROSTU_LOCALIZATION_HEADER}"
  "${BROSTU_RESOURCE_BUNDLE_HEADER}"
  "${BROSTU_RESOURCE_BUNDLE_SOURCE}"
  PROPERTIES GENERATED TRUE)

set(BROSTU_HEADERS
    include/brosdk.hpp
    include/brosdk_err_map.hpp
    include/brostu.h
    include/config.h
    include/resource_bundle.h
    include/storage.h
    include/types.h
    include/brosdk/interface/brosdk.h
    include/wxui/about.h
    include/wxui/app.h
    include/wxui/font.h
    include/wxui/frame.h
    include/wxui/json_log.h
    include/wxui/login.h
    include/wxui/native_chrome.h
    "${BROSTU_LOCALIZATION_HEADER}"
    "${BROSTU_RESOURCE_BUNDLE_HEADER}")
set(BROSTU_SOURCES
    src/brosdk.cc
    src/brosdk_request.cc
    src/brostu.cc
    src/config.cc
    src/main.cc
    src/resource_bundle.cc
    src/storage.cc
    src/wxui/about.cc
    src/wxui/app.cc
    src/wxui/font.cc
    src/wxui/frame.cc
    src/wxui/json_log.cc
    src/wxui/login.cc
    "${BROSTU_RESOURCE_BUNDLE_SOURCE}")
if(APPLE)
  list(APPEND BROSTU_SOURCES src/wxui/native_chrome_mac.mm)
else()
  list(APPEND BROSTU_SOURCES src/wxui/native_chrome.cc)
endif()

set(BROSTU_ICON_ICO "${BROSTU_RESOURCE_DIR}/logo.ico")
set(BROSTU_ICON_ICNS "${BROSTU_RESOURCE_DIR}/logo.icns")
if(WIN32 AND EXISTS "${BROSTU_ICON_ICO}")
  set(BROSTU_GENERATED_RC "${BROSTU_GENERATED_DIR}/brostu.rc")
  file(TO_CMAKE_PATH "${BROSTU_ICON_ICO}" BROSTU_ICON_ICO_RC)
  configure_file("${BROSTU_RESOURCE_DIR}/brostu.rc.in"
                 "${BROSTU_GENERATED_RC}" @ONLY)
  list(APPEND BROSTU_SOURCES "${BROSTU_GENERATED_RC}")
endif()
if(APPLE AND EXISTS "${BROSTU_ICON_ICNS}")
  list(APPEND BROSTU_SOURCES "${BROSTU_ICON_ICNS}")
  set_source_files_properties("${BROSTU_ICON_ICNS}"
                              PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
endif()

add_executable(brostu WIN32 MACOSX_BUNDLE
               ${BROSTU_SOURCES} ${BROSTU_HEADERS} ${BROSTU_RESOURCE_FILES})
add_dependencies(brostu brostu_resources)
target_compile_features(brostu PRIVATE cxx_std_20)

file(TO_CMAKE_PATH "${BROSTU_RESOURCE_DIR}" BROSTU_RESOURCE_DIR_DEFINITION)
target_compile_definitions(
  brostu
  PRIVATE ${BROSTU_LANGUAGE_DEFINITION}
          "BROSTU_SOURCE_RES_DIR=\"${BROSTU_RESOURCE_DIR_DEFINITION}\""
          "$<$<CONFIG:Debug>:BROSTU_DEBUG_BUILD=1>"
          "$<$<NOT:$<CONFIG:Debug>>:BROSTU_USE_EMBEDDED_RESOURCES=1>")
target_include_directories(
  brostu
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include"
          "${CMAKE_CURRENT_SOURCE_DIR}"
          "${BROSTU_GENERATED_DIR}"
          "${xs3RDPARTY_DIR}"
          "${xs3RDPARTY_DIR}/dispatch"
          "${xs3RDPARTY_DIR}/rapidjson/include"
          "${xs3RDPARTY_DIR}/cpp-httplib"
          "${xs3RDPARTY_DIR}/utfcpp/source")
target_link_libraries(
  brostu
  PRIVATE libwxui libstl libsys libconv libcrypt
          unofficial::sqlite3::sqlite3)

if(WIN32)
  find_package(dlfcn-win32 CONFIG REQUIRED)
  target_link_libraries(
    brostu PRIVATE dlfcn-win32::dl gdi32 wldap32 winmm bcrypt crypt32
                   normaliz ws2_32 comctl32 shell32)
elseif(APPLE)
  target_link_libraries(
    brostu PRIVATE
    "-framework CoreFoundation"
    "-framework Cocoa"
    "-framework CoreGraphics"
    "-framework IOKit"
    "-framework Security"
    "-framework SystemConfiguration"
    "-liconv")
else()
  target_link_libraries(brostu PRIVATE ${CMAKE_DL_LIBS} pthread resolv m rt)
endif()

if(MSVC)
  target_compile_options(brostu PRIVATE /W4 /permissive- /EHsc /utf-8)
  msvc_use_pch(brostu "${CMAKE_CURRENT_SOURCE_DIR}/include/brostu.h"
               "${CMAKE_CURRENT_SOURCE_DIR}/src/brostu.cc")
else()
  target_compile_options(brostu PRIVATE -Wall -Wextra -Wpedantic
                                         -finput-charset=UTF-8)
endif()

if(APPLE)
  set_target_properties(
    brostu PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "BroSTU"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.orbitbridge.brostu"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${CMAKE_PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${CMAKE_PROJECT_VERSION}")
  if(EXISTS "${BROSTU_ICON_ICNS}")
    set_target_properties(brostu PROPERTIES MACOSX_BUNDLE_ICON_FILE "logo.icns")
  endif()
endif()

set_target_properties(
  brostu PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY "${xsBIN_DIR}/$<CONFIG>"
  LIBRARY_OUTPUT_DIRECTORY "${xsBIN_DIR}/$<CONFIG>"
  ARCHIVE_OUTPUT_DIRECTORY "${xsBIN_DIR}/$<CONFIG>"
  FOLDER "projects"
  VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:brostu>")
