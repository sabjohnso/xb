# RELAX NG test suite (spectest.xml of James Clark) conformance run.
#
# test/CMakeLists.txt adds this directory only when xb_BUILD_RELAX_NG_SUITE is
# ON.  The configure then gets spectest.xml: the local copy that
# xb_RELAX_NG_SPECTEST_FILE names, or else the pinned file
# (cmake/xb_deps.cmake), whose SHA-256 hash it checks.  The build makes the
# driver xb_relaxng_suite and its unit tests.  CTest gets one test with the
# label "relax-ng-suite".
#
# The test fails on a regression and on an unexpected pass.  After a change
# that makes xb pass or fail other checks, write the expectations file again,
# and examine the diff before you commit it:
#
#   cmake --build <build> --config <config> --target xb_relaxng_write_expectations

if(xb_RELAX_NG_SPECTEST_FILE)
  set(relaxng_spectest "${xb_RELAX_NG_SPECTEST_FILE}")
else()
  set(relaxng_spectest "${CMAKE_CURRENT_BINARY_DIR}/spectest.xml")
  if(NOT EXISTS "${relaxng_spectest}")
    file(DOWNLOAD
      "https://raw.githubusercontent.com/relaxng/jing-trang/${relaxng_spectest_GIT_COMMIT}/mod/rng-validate/test/spectest.xml"
      "${relaxng_spectest}"
      EXPECTED_HASH "SHA256=${relaxng_spectest_SHA256}"
      STATUS relaxng_download_status)
    list(GET relaxng_download_status 0 relaxng_download_code)
    if(NOT relaxng_download_code EQUAL 0)
      file(REMOVE "${relaxng_spectest}")
      message(FATAL_ERROR
        "xb_BUILD_RELAX_NG_SUITE: cannot download spectest.xml: "
        "${relaxng_download_status}.  Set xb_RELAX_NG_SPECTEST_FILE to a "
        "copy of the pinned file, or clear it to download.")
    endif()
  endif()
endif()

if(NOT EXISTS "${relaxng_spectest}")
  message(FATAL_ERROR
    "xb_BUILD_RELAX_NG_SUITE: ${relaxng_spectest} does not exist.")
endif()

# A local copy must be the pinned file too, so that the expectations match.
file(SHA256 "${relaxng_spectest}" relaxng_spectest_actual_sha256)
if(NOT relaxng_spectest_actual_sha256 STREQUAL relaxng_spectest_SHA256)
  message(FATAL_ERROR
    "xb_BUILD_RELAX_NG_SUITE: ${relaxng_spectest} has the SHA-256 hash "
    "${relaxng_spectest_actual_sha256}, and the pin is "
    "${relaxng_spectest_SHA256}.")
endif()

# --- The driver and its unit tests -----------------------------------------

# xb_relaxng_core is the driver.  It knows a RELAX NG processor only through
# processor.hpp.  It links xb only for the XML reader of spectest.xml.
add_library(xb_relaxng_core STATIC
  driver.cpp
  report.cpp
  runner.cpp
  spectest.cpp)
target_include_directories(xb_relaxng_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(xb_relaxng_core PUBLIC xb_suite_common
  PRIVATE xb::library)
target_compile_features(xb_relaxng_core PUBLIC cxx_std_${xb_CXX_STANDARD})

# xb_relaxng_xb is the processor that uses xb.  The xb headers are private to
# the two libraries, so a test of the driver cannot include them.
add_library(xb_relaxng_xb STATIC xb_processor.cpp)
target_link_libraries(xb_relaxng_xb PUBLIC xb_relaxng_core
  PRIVATE xb_suite_grammar xb::library)

add_executable(xb_relaxng_unit_test
  unit/driver_test.cpp
  unit/report_test.cpp
  unit/runner_property_test.cpp
  unit/runner_test.cpp
  unit/spectest_property_test.cpp
  unit/spectest_test.cpp
  unit/xb_processor_test.cpp)
target_link_libraries(xb_relaxng_unit_test PRIVATE
  Catch2::Catch2WithMain rapidcheck xb_relaxng_xb)
target_compile_definitions(xb_relaxng_unit_test PRIVATE
  XB_RELAXNG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/unit/data")
ctest_deps_add_test(NAME xb_relaxng_unit_test TARGET xb_relaxng_unit_test)

add_executable(xb_relaxng_suite main.cpp)
target_link_libraries(xb_relaxng_suite PRIVATE xb_relaxng_xb)

# --- The conformance run -----------------------------------------------------
#
# The test uses add_test and not ctest_deps_add_test: its result depends on
# the expectations file, and ctest_deps runs a test again only when its
# executable changes.

set(relaxng_arguments
  --spectest "${relaxng_spectest}"
  --expectations "${CMAKE_CURRENT_SOURCE_DIR}/expectations.txt"
  --work-dir "${CMAKE_CURRENT_BINARY_DIR}/work")
add_test(NAME xb_relaxng_suite
  COMMAND xb_relaxng_suite ${relaxng_arguments})
set_tests_properties(xb_relaxng_suite PROPERTIES
  LABELS relax-ng-suite
  TIMEOUT 3600)

# --- The compact syntax run ----------------------------------------------------
#
# xb_relaxng_compact_suite writes each correct schema of spectest.xml as RNC
# with rng_compact_write, reads the RNC again with rng_compact_parser, and
# checks the same valid and invalid documents.  Its expectations file is
# expectations-compact.txt.

add_executable(xb_relaxng_compact_suite main_compact.cpp)
target_link_libraries(xb_relaxng_compact_suite PRIVATE xb_relaxng_xb)

set(relaxng_compact_arguments
  --spectest "${relaxng_spectest}"
  --expectations "${CMAKE_CURRENT_SOURCE_DIR}/expectations-compact.txt"
  --work-dir "${CMAKE_CURRENT_BINARY_DIR}/work-compact")
add_test(NAME xb_relaxng_compact_suite
  COMMAND xb_relaxng_compact_suite ${relaxng_compact_arguments})
set_tests_properties(xb_relaxng_compact_suite PROPERTIES
  LABELS relax-ng-suite
  TIMEOUT 3600)

add_custom_target(xb_relaxng_write_expectations
  COMMAND xb_relaxng_suite ${relaxng_arguments} --write-expectations
  COMMAND xb_relaxng_compact_suite ${relaxng_compact_arguments}
          --write-expectations
  COMMENT "Writing the RELAX NG suite expectations files"
  VERBATIM)
