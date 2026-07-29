project(libconv LANGUAGES CXX)

set(LIBCONV_SOURCES src/libconv.cc)
if(WIN32)
  list(APPEND LIBCONV_SOURCES src/windows.cc)
endif()

add_library(libconv STATIC include/libconv.hpp ${LIBCONV_SOURCES})
target_compile_features(libconv PUBLIC cxx_std_20)
target_include_directories(
  libconv
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
         "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE "${xs3RDPARTY_DIR}/utfcpp/source")

if(MSVC)
  target_compile_options(libconv PRIVATE /W3 /wd4996)
endif()
