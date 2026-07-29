cmake_minimum_required(VERSION 3.15)
project(dispatch)

# ---------------------------------------------------------------------------
# Collect all public header files recursively for IDE visibility. This target
# has NO build commands and does NOT participate in compilation; it exists
# solely so that IDEs (Visual Studio, CLion, etc.) show the headers in the
# project/solution tree for easy browsing and navigation.
# ---------------------------------------------------------------------------
file(GLOB_RECURSE 3RDPARTY_DISPATCH_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
     "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp" "${CMAKE_CURRENT_SOURCE_DIR}/*.hxx"
     "${CMAKE_CURRENT_SOURCE_DIR}/*.hh")

add_custom_target(${PROJECT_NAME} SOURCES ${3RDPARTY_DISPATCH_HEADERS})


# Preserve the on-disk folder hierarchy inside the IDE project tree.
# source_group( TREE "${CMAKE_CURRENT_SOURCE_DIR}" PREFIX "include" FILES
# ${3RDPARTY_DISPATCH_HEADERS})
