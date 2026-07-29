# BroSTU project layout.

option(xsUSE_3RDPARTY "Enable configure 3rd party libraries" ON)
option(xsUSE_PROJECTS "Enable configure projects" ON)

# Add directories in dependency order so reusable libraries exist before the
# application is configured.
if(xsUSE_3RDPARTY)
  add_subdirectory(${xsSOURCE_DIR}/3rdparty)
endif()
if(xsUSE_PROJECTS)
  add_subdirectory(${xsSOURCE_DIR}/projects)
endif()
