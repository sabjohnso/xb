add_subdirectory(include)
add_subdirectory(lib)
add_subdirectory(bin)

add_custom_target(xb_check_namespace_uris ALL
  COMMAND "${CMAKE_COMMAND}" "-DROOT=${PROJECT_SOURCE_DIR}"
          -P "${PROJECT_SOURCE_DIR}/cmake/check_namespace_uris.cmake"
  COMMENT "Checking for duplicate XML namespace URI literals"
  VERBATIM)
add_dependencies(xb_objects xb_check_namespace_uris)
