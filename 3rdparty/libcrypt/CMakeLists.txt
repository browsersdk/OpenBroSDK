project(libcrypt LANGUAGES CXX)

file(GLOB LIBCRYPT_HEADERS CONFIGURE_DEPENDS "include/*.h")
file(GLOB LIBCRYPT_SOURCES CONFIGURE_DEPENDS "src/*.cc")

find_package(OpenSSL REQUIRED)
add_library(libcrypt STATIC ${LIBCRYPT_HEADERS} ${LIBCRYPT_SOURCES})
target_compile_features(libcrypt PUBLIC cxx_std_20)
target_include_directories(
  libcrypt
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
         "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(libcrypt PUBLIC OpenSSL::Crypto)

if(MSVC)
  target_compile_options(libcrypt PRIVATE /W3 /wd4996)
endif()
