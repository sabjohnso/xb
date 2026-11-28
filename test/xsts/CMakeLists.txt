# W3C XML Schema Test Suite (XSTS) conformance run.
#
# test/CMakeLists.txt adds this directory only when xb_BUILD_XSTS is ON.  The
# configure then gets the suite: the local copy that xb_XSTS_SOURCE_DIR names,
# or else the pinned archive (cmake/xb_deps.cmake), whose SHA-256 hash it
# checks.  The build makes the driver xb_xsts and its unit tests.  CTest gets
# one test for each contributor of the suite, with the label "xsts".
#
# A conformance test fails on a regression and on an unexpected pass.  After a
# change that makes xb pass or fail other tests, write the expectations files
# again, and examine the diff before you commit it:
#
#   cmake --build <build> --config <config> --target xb_xsts_write_expectations

include(FetchContent)

if(xb_XSTS_SOURCE_DIR)
  set(xsts_suite_dir "${xb_XSTS_SOURCE_DIR}")
else()
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  FetchContent_Declare(xsdtests
    URL "https://github.com/w3c/xsdtests/archive/${xsdtests_GIT_COMMIT}.tar.gz"
    URL_HASH "SHA256=${xsdtests_ARCHIVE_SHA256}")
  FetchContent_MakeAvailable(xsdtests)
  set(xsts_suite_dir "${xsdtests_SOURCE_DIR}")
endif()

if(NOT EXISTS "${xsts_suite_dir}/suite.xml")
  message(FATAL_ERROR
    "xb_BUILD_XSTS: ${xsts_suite_dir} has no suite.xml.  Set "
    "xb_XSTS_SOURCE_DIR to a copy of https://github.com/w3c/xsdtests, or "
    "clear it to download the pinned archive.")
endif()

# The contributors are the first directories of the test sets in suite.xml,
# so each test set of the suite is in exactly one CTest test.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${xsts_suite_dir}/suite.xml")
file(STRINGS "${xsts_suite_dir}/suite.xml" xsts_refs REGEX "testSetRef")
set(xsts_contributors)
foreach(ref IN LISTS xsts_refs)
  if(ref MATCHES "href=\"([^/\"]+)/")
    list(APPEND xsts_contributors "${CMAKE_MATCH_1}")
  endif()
endforeach()
list(REMOVE_DUPLICATES xsts_contributors)

# --- The driver and its unit tests -----------------------------------------

# xb_xsts_core is the driver.  It knows a schema processor only through
# processor.hpp.  It links xb only for the XML reader of the catalog.
add_library(xb_xsts_core STATIC
  arguments.cpp
  catalog.cpp
  comparison.cpp
  driver.cpp
  expectations.cpp
  file_io.cpp
  report.cpp
  runner.cpp
  selection.cpp)
target_include_directories(xb_xsts_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(xb_xsts_core PRIVATE xb::library)
target_compile_features(xb_xsts_core PUBLIC cxx_std_${xb_CXX_STANDARD})

# xb_xsts_xb is the processor that uses the validator of xb.  The xb headers
# are private to the two libraries, so a test of the driver cannot include
# them.
add_library(xb_xsts_xb STATIC xb_processor.cpp)
target_link_libraries(xb_xsts_xb PUBLIC xb_xsts_core PRIVATE xb::library)

add_executable(xb_xsts_unit_test
  unit/arguments_test.cpp
  unit/catalog_test.cpp
  unit/comparison_test.cpp
  unit/driver_test.cpp
  unit/expectations_test.cpp
  unit/report_test.cpp
  unit/runner_test.cpp
  unit/selection_test.cpp
  unit/verdict_test.cpp
  unit/xb_processor_test.cpp)
target_link_libraries(xb_xsts_unit_test PRIVATE
  Catch2::Catch2WithMain rapidcheck xb_xsts_xb)
target_compile_definitions(xb_xsts_unit_test PRIVATE
  XB_XSTS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/unit/data")
ctest_deps_add_test(NAME xb_xsts_unit_test TARGET xb_xsts_unit_test)

add_executable(xb_xsts main.cpp)
target_link_libraries(xb_xsts PRIVATE xb_xsts_xb)

# --- The conformance run -----------------------------------------------------
#
# These tests use add_test and not ctest_deps_add_test: their result depends
# on the expectations files and on the suite, and ctest_deps runs a test
# again only when its executable changes.

set(xsts_expectations_dir "${CMAKE_CURRENT_SOURCE_DIR}/expectations")
set(xsts_write_commands)
foreach(contributor IN LISTS xsts_contributors)
  set(xsts_arguments
    --suite "${xsts_suite_dir}"
    --contributor "${contributor}"
    --expectations "${xsts_expectations_dir}/${contributor}.txt")
  add_test(NAME xb_xsts_${contributor}
    COMMAND xb_xsts ${xsts_arguments})
  set_tests_properties(xb_xsts_${contributor} PROPERTIES
    LABELS xsts
    TIMEOUT 3600)
  list(APPEND xsts_write_commands
    COMMAND xb_xsts ${xsts_arguments} --write-expectations)
endforeach()

add_custom_target(xb_xsts_write_expectations
  ${xsts_write_commands}
  COMMENT "Writing the XSTS expectations files"
  VERBATIM)
