add_subdirectory(libstl)
add_subdirectory(libconv)
add_subdirectory(libsys)
add_subdirectory(libcrypt)
add_subdirectory(libwxui)

foreach(_target IN ITEMS libstl libconv libsys libcrypt libwxui)
  set_target_properties(${_target} PROPERTIES FOLDER "3rdparty")
endforeach()
