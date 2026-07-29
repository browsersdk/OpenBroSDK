set(_orbitbridge_projects brostu)
set(ORBITBRIDGE_PROJECTS_MISC_FOLDER "projects")

foreach(entry_project_name IN LISTS _orbitbridge_projects)
  set(entry "${CMAKE_CURRENT_SOURCE_DIR}/${entry_project_name}")
  if(NOT IS_DIRECTORY "${entry}" OR
     NOT EXISTS "${entry}/CMakeLists.txt")
    continue()
  endif()

  add_subdirectory("${entry}")
  if(TARGET ${entry_project_name})
    set_target_properties(${entry_project_name} PROPERTIES FOLDER "projects")
  endif()
endforeach()
