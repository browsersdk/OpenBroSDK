project(libwxui)

gfn_project_source_get(${CMAKE_CURRENT_SOURCE_DIR} OUT_HEADER_S OUT_SOURCE_S)
set(SOURCES ${OUT_HEADER_S} ${OUT_SOURCE_S})

add_library(${PROJECT_NAME} STATIC ${SOURCES})
set_target_properties(${PROJECT_NAME} PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
if(MSVC)
  target_compile_options(
    ${PROJECT_NAME} PRIVATE
      /FS          # Serialize PDB writes (prevent C1041 in parallel builds)
      $<$<C_COMPILER_ID:MSVC>:/W3>
      $<$<C_COMPILER_ID:MSVC>:/wd4996>
      $<$<CXX_COMPILER_ID:MSVC>:/W3>
      $<$<CXX_COMPILER_ID:MSVC>:/wd4996>)
endif(MSVC)
# PUBLIC: consumers that link libwxui automatically get these include dirs.
# PRIVATE: build-only headers not needed by consumers.
target_include_directories(
  ${PROJECT_NAME}
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}
         ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE ${xs3RDPARTY_DIR}
          ${xs3RDPARTY_DIR}/rapidjson/include
          ${xs3RDPARTY_DIR}/utfcpp/source)

# ── wxWidgets linkage ─────────────────────────────────────────────────────
# PUBLIC so that consumers (e.g. brostu) get wx include dirs / libs
# transitively without needing their own wx discovery.
find_package(wxWidgets REQUIRED COMPONENTS core base xml aui html)
if(wxWidgets_FOUND)
  if(DEFINED wxWidgets_USE_FILE AND EXISTS "${wxWidgets_USE_FILE}")
    include("${wxWidgets_USE_FILE}")
    target_include_directories(${PROJECT_NAME} PUBLIC ${wxWidgets_INCLUDE_DIRS})
    target_link_libraries(${PROJECT_NAME} PUBLIC ${wxWidgets_LIBRARIES})
    # Propagate wx platform macros (__WXOSX_COCOA__, __WXMAC__, etc.) as
    # target interface compile definitions so consumers (e.g. brostu) get
    # them transitively. wxWidgets_USE_FILE only calls add_definitions()
    # which is directory-scoped and does NOT propagate to other directories.
    if(wxWidgets_DEFINITIONS)
      target_compile_definitions(${PROJECT_NAME} PUBLIC ${wxWidgets_DEFINITIONS})
    endif()
    if(wxWidgets_DEFINITIONS_DEBUG)
      target_compile_definitions(${PROJECT_NAME} PUBLIC
        $<$<CONFIG:Debug>:${wxWidgets_DEFINITIONS_DEBUG}>)
    endif()
  elseif(TARGET wx::core)
    target_link_libraries(${PROJECT_NAME} PUBLIC wx::core wx::xml)
    if(TARGET wx::aui)
      target_link_libraries(${PROJECT_NAME} PUBLIC wx::aui)
    endif()
    if(TARGET wx::html)
      target_link_libraries(${PROJECT_NAME} PUBLIC wx::html)
    endif()
  else()
    target_include_directories(${PROJECT_NAME} PUBLIC ${wxWidgets_INCLUDE_DIRS})
    target_link_libraries(${PROJECT_NAME} PUBLIC ${wxWidgets_LIBRARIES})
  endif()
endif()

# ── WebP (required by wxWidgets 3.3 core for image support) ──────────────
find_package(WebP CONFIG QUIET)
if(TARGET WebP::webp)
  target_link_libraries(${PROJECT_NAME} PUBLIC
    WebP::webp WebP::webpdemux WebP::libwebpmux)
endif()

find_package(fmt CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PUBLIC fmt::fmt)

include(GNUInstallDirs)
install(
  TARGETS ${PROJECT_NAME}
  RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
  ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
  LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(DIRECTORY include/ DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")
