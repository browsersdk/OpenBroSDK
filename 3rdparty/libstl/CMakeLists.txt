project(libstl LANGUAGES CXX)

file(GLOB LIBSTL_HEADERS CONFIGURE_DEPENDS "include/*.hpp")
file(GLOB LIBSTL_SOURCES CONFIGURE_DEPENDS "src/*.cc")

add_library(libstl STATIC ${LIBSTL_HEADERS} ${LIBSTL_SOURCES})
target_compile_features(libstl PUBLIC cxx_std_20)
target_include_directories(
  libstl
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
         "${CMAKE_CURRENT_SOURCE_DIR}/include"
  PRIVATE "${xs3RDPARTY_DIR}"
          "${xs3RDPARTY_DIR}/rapidjson/include"
          "${xs3RDPARTY_DIR}/cpp-httplib"
          "${xs3RDPARTY_DIR}/utfcpp/source")

if(MSVC)
  target_compile_options(libstl PRIVATE /W3 /wd4996)
endif()
