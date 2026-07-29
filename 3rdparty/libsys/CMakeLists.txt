project(libsys LANGUAGES CXX)

set(LIBSYS_SOURCES
    include/libsys.hpp
    src/device_fp.hpp
    src/egress_probe_executor.hpp
    src/gpu_info.hpp
    src/libsys.h
    src/libsys.cc
    src/net_env_impl.hpp
    src/stacktrace.cc)

if(WIN32)
  list(APPEND LIBSYS_SOURCES
       src/windows/device.cc
       src/windows/egress.cc
       src/windows/gpu.cc
       src/windows/net.cc
       src/windows/os.cc
       src/windows/utils.cc)
elseif(APPLE)
  enable_language(OBJCXX)
  list(APPEND LIBSYS_SOURCES
       src/apple/activation.mm
       src/apple/device.cc
       src/apple/egress.mm
       src/apple/gpu.mm
       src/apple/net.cc
       src/apple/os.cc
       src/apple/utils.cc)
else()
  list(APPEND LIBSYS_SOURCES
       src/linux/device.cc
       src/linux/egress.cc
       src/linux/gpu.cc
       src/linux/net.cc
       src/linux/os.cc
       src/linux/utils.cc)
endif()

find_package(Threads REQUIRED)
add_library(libsys STATIC ${LIBSYS_SOURCES})
target_compile_features(libsys PUBLIC cxx_std_20)
target_include_directories(
  libsys
  PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}"
         "${CMAKE_CURRENT_SOURCE_DIR}/include"
         "${xs3RDPARTY_DIR}"
  PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src"
          "${xs3RDPARTY_DIR}/rapidjson/include"
          "${xs3RDPARTY_DIR}/cpp-httplib"
          "${xs3RDPARTY_DIR}/utfcpp/source")
target_link_libraries(libsys PUBLIC libstl libconv Threads::Threads)

if(WIN32)
  target_link_libraries(libsys PUBLIC dbghelp dxgi setupapi iphlpapi winhttp dnsapi ws2_32)
elseif(APPLE)
  set_source_files_properties(
    src/apple/activation.mm src/apple/egress.mm src/apple/gpu.mm
    PROPERTIES COMPILE_FLAGS "-fobjc-arc")
  target_compile_options(libsys PRIVATE -Wno-deprecated-declarations)
  target_link_libraries(
    libsys PUBLIC
    "-framework IOKit"
    "-framework Metal"
    "-framework AppKit"
    "-framework Foundation"
    "-framework CoreFoundation"
    "-framework SystemConfiguration"
    "-framework Security"
    "-framework ApplicationServices")
else()
  target_link_libraries(libsys PUBLIC ${CMAKE_DL_LIBS})
endif()

if(MSVC)
  target_compile_options(libsys PRIVATE /W3 /wd4554 /wd4996)
endif()
