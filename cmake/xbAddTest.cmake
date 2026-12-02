# xb_add_test(NAME <name> TARGET <executable> [ARGS <args>...]
#             [FUNCTIONS <read|codegen|validate|convert>...])
#
# Registers one CTest test for a test executable, with the CTest label
# "fn:<function>" for each function that the test exercises.
# scripts/feature_coverage.py runs each test with such a label alone, with
# the environment variable XB_FEATURE_LOG set.
#
# Without xb_FEATURE_COVERAGE, the test is a ctest_deps_add_test: the build
# runs the executable, and ctest reports the stored result.  A stored result
# does not run the executable, so with xb_FEATURE_COVERAGE the test is a
# plain add_test: ctest runs the executable, and the feature log gets the
# documents that the run reads.
function(xb_add_test)
  cmake_parse_arguments(ARG "" "NAME;TARGET" "ARGS;FUNCTIONS" ${ARGN})
  if(NOT ARG_NAME OR NOT ARG_TARGET)
    message(FATAL_ERROR "xb_add_test: NAME and TARGET are required")
  endif()

  if(xb_FEATURE_COVERAGE)
    add_test(NAME ${ARG_NAME} COMMAND ${ARG_TARGET} ${ARG_ARGS})
  else()
    ctest_deps_add_test(NAME ${ARG_NAME} TARGET ${ARG_TARGET}
                        ARGS ${ARG_ARGS})
  endif()

  set(labels)
  foreach(function IN LISTS ARG_FUNCTIONS)
    if(NOT function MATCHES "^(read|codegen|validate|convert)$")
      message(FATAL_ERROR "xb_add_test: unknown function '${function}'")
    endif()
    list(APPEND labels "fn:${function}")
  endforeach()
  if(labels)
    set_property(TEST ${ARG_NAME} APPEND PROPERTY LABELS ${labels})
  endif()
endfunction()
