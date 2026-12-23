# The tests of the Python scripts in scripts/, and the check that the
# feature catalog (conformance/feature-catalog.tsv) agrees with the pinned
# specifications.  They need Python 3; without it, CMake does not add them.
#
# The check returns 77 (skipped) when specs/ is missing: run
# scripts/fetch-specs.py first.

find_package(Python3 COMPONENTS Interpreter)

if(Python3_Interpreter_FOUND)
  foreach(script IN ITEMS fetch_specs feature_catalog feature_coverage)
    add_test(NAME xb_script_${script}_test
      COMMAND Python3::Interpreter -I
              ${PROJECT_SOURCE_DIR}/scripts/test_${script}.py)
  endforeach()

  add_test(NAME xb_feature_catalog_current
    COMMAND Python3::Interpreter -I
            ${PROJECT_SOURCE_DIR}/scripts/feature_catalog.py --check)
  set_tests_properties(xb_feature_catalog_current PROPERTIES
    SKIP_RETURN_CODE 77
    LABELS conformance)

  # The feature coverage gate (scripts/feature_coverage.py).  It runs each
  # test that has a label fn:read, fn:codegen, fn:validate or fn:convert
  # alone, with XB_FEATURE_LOG set, and compares the documents that the test
  # read with conformance/feature-coverage.tsv.  The gate has no fn label,
  # so it does not run itself.  The script returns 77 (skipped) when specs/
  # is missing.
  #
  # The target xb_feature_coverage_write writes the coverage file again.
  #
  # conformance/feature-coverage.tsv records the features that the tests
  # read with the integration tests in the build.  Most RELAX NG compact
  # syntax features come only from the DocBook integration test.  Without
  # the integration tests, the gate reports these features as lost.
  if(xb_FEATURE_COVERAGE AND NOT xb_BUILD_INTEGRATION_TESTS)
    message(FATAL_ERROR
      "xb_FEATURE_COVERAGE needs xb_BUILD_INTEGRATION_TESTS=ON: "
      "conformance/feature-coverage.tsv records the features that the "
      "integration tests read.")
  endif()
  if(xb_FEATURE_COVERAGE)
    set(xb_feature_coverage_command
      Python3::Interpreter -I
      ${PROJECT_SOURCE_DIR}/scripts/feature_coverage.py
      --run ${PROJECT_BINARY_DIR}
      --config $<CONFIG>
      --log ${PROJECT_BINARY_DIR}/feature-log)

    add_test(NAME xb_feature_coverage_gate
      COMMAND ${xb_feature_coverage_command} --check)
    set_tests_properties(xb_feature_coverage_gate PROPERTIES
      SKIP_RETURN_CODE 77
      LABELS conformance
      # The gate runs the labeled tests again.  Some of them use a directory
      # in the temporary directory whose name has only the name of the test,
      # so the gate must not run with them at the same time.
      RUN_SERIAL TRUE)

    add_custom_target(xb_feature_coverage_write
      COMMAND ${xb_feature_coverage_command}
      WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
      COMMENT "Writing conformance/feature-coverage.tsv"
      USES_TERMINAL
      VERBATIM)
  endif()
endif()

add_test(NAME xb_check_namespace_uris_test
  COMMAND "${CMAKE_COMMAND}" -P "${CMAKE_CURRENT_SOURCE_DIR}/check_namespace_uris.cmake")
