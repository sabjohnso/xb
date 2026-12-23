# W3C XML Conformance Test Suite (xmlts20130923) run for the DTD support.
#
# test/CMakeLists.txt adds this directory only when xb_BUILD_XML_CONFORMANCE is
# ON.  The configure then gets the suite: the local copy that
# xb_XML_CONFORMANCE_SOURCE_DIR names (the directory xmlconf), or else the
# pinned archive (cmake/xb_deps.cmake), whose SHA-256 hash it checks.  The
# build makes the driver xb_xmlconf_suite and its unit tests.  CTest gets one
# test for each part of the suite (the first directory of the test files), with
# the label "xml-conformance".
#
# The driver selects the tests for XML 1.0, edition 5, and the tests of
# Namespaces in XML 1.0.  A not-wf test expects that the XML reader of xb
# refuses the document, and so does a test with NAMESPACE="no" (a document
# that is not namespace-well-formed).  A valid and an invalid test expect the
# verdict of the DTD of the document: the internal subset and the external
# subset, read with dtd_parser, translated, compiled and used by the
# validator.  When the validity cannot be checked, the test checks that the
# reader of xb accepts the document.  An error test is not run.
#
# A conformance test fails on a regression and on an unexpected pass.  After a
# change that makes xb pass or fail other tests, write the expectations files
# again, and examine the diff before you commit it:
#
#   cmake --build <build> --config <config> --target xb_xmlconf_write_expectations

if(xb_XML_CONFORMANCE_SOURCE_DIR)
  set(xmlconf_suite_dir "${xb_XML_CONFORMANCE_SOURCE_DIR}")
else()
  set(xmlconf_archive "${CMAKE_CURRENT_BINARY_DIR}/xmlts.tar.gz")
  set(xmlconf_extract_dir "${CMAKE_CURRENT_BINARY_DIR}/suite")
  set(xmlconf_suite_dir "${xmlconf_extract_dir}/xmlconf")
  if(NOT EXISTS "${xmlconf_suite_dir}/xmlconf.xml")
    file(DOWNLOAD "${xmlconf_ARCHIVE_URL}" "${xmlconf_archive}"
      EXPECTED_HASH "SHA256=${xmlconf_ARCHIVE_SHA256}"
      STATUS xmlconf_download_status)
    list(GET xmlconf_download_status 0 xmlconf_download_code)
    if(NOT xmlconf_download_code EQUAL 0)
      file(REMOVE "${xmlconf_archive}")
      message(FATAL_ERROR
        "xb_BUILD_XML_CONFORMANCE: cannot download ${xmlconf_ARCHIVE_URL}: "
        "${xmlconf_download_status}.  Set xb_XML_CONFORMANCE_SOURCE_DIR to "
        "the directory xmlconf of the pinned suite, or clear it to download.")
    endif()
    file(REMOVE_RECURSE "${xmlconf_extract_dir}")
    file(MAKE_DIRECTORY "${xmlconf_extract_dir}")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E tar xzf "${xmlconf_archive}"
      WORKING_DIRECTORY "${xmlconf_extract_dir}"
      RESULT_VARIABLE xmlconf_extract_result)
    if(NOT xmlconf_extract_result EQUAL 0)
      file(REMOVE_RECURSE "${xmlconf_extract_dir}")
      message(FATAL_ERROR
        "xb_BUILD_XML_CONFORMANCE: cannot extract ${xmlconf_archive}")
    endif()
  endif()
endif()

if(NOT EXISTS "${xmlconf_suite_dir}/xmlconf.xml")
  message(FATAL_ERROR
    "xb_BUILD_XML_CONFORMANCE: ${xmlconf_suite_dir} has no xmlconf.xml.  Set "
    "xb_XML_CONFORMANCE_SOURCE_DIR to the directory xmlconf of "
    "xmlts20130923, or clear it to download the pinned archive.")
endif()

# --- The driver and its unit tests -----------------------------------------

# xb_xmlconf_core is the driver.  It knows an XML processor only through
# processor.hpp.  It links xb only for the XML reader of the catalog.
add_library(xb_xmlconf_core STATIC
  fixtures.cpp
  catalog.cpp
  doctype.cpp
  driver.cpp
  report.cpp
  runner.cpp)
target_include_directories(xb_xmlconf_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(xb_xmlconf_core PUBLIC xb_suite_common
  PRIVATE xb::library)
target_compile_features(xb_xmlconf_core PUBLIC cxx_std_${xb_CXX_STANDARD})

# xb_xmlconf_xb is the processor that uses xb.  The xb headers are private to
# the two libraries, so a test of the driver cannot include them.
add_library(xb_xmlconf_xb STATIC xb_processor.cpp entity_reader.cpp output.cpp)
target_link_libraries(xb_xmlconf_xb PUBLIC xb_xmlconf_core
  PRIVATE EXPAT::EXPAT xb::library)
target_include_directories(xb_xmlconf_xb PRIVATE ${PROJECT_SOURCE_DIR}/src/lib)

add_executable(xb_xmlconf_unit_test
  unit/catalog_property_test.cpp
  unit/catalog_test.cpp
  unit/doctype_property_test.cpp
  unit/doctype_test.cpp
  unit/driver_test.cpp
  unit/report_test.cpp
  unit/runner_property_test.cpp
  unit/runner_test.cpp
  unit/xb_processor_test.cpp)
target_link_libraries(xb_xmlconf_unit_test PRIVATE
  Catch2::Catch2WithMain rapidcheck xb_xmlconf_xb)
target_compile_definitions(xb_xmlconf_unit_test PRIVATE
  XB_XMLCONF_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/unit/data")
ctest_deps_add_test(NAME xb_xmlconf_unit_test TARGET xb_xmlconf_unit_test)

add_executable(xb_xmlconf_suite main.cpp)
target_link_libraries(xb_xmlconf_suite PRIVATE xb_xmlconf_xb)

# --- The conformance run -----------------------------------------------------
#
# The tests use add_test and not ctest_deps_add_test: their result depends on
# the expectations files, and ctest_deps runs a test again only when its
# executable changes.

set(xmlconf_parts eduni ibm japanese oasis sun xmltest)
set(xmlconf_write_commands)
foreach(part IN LISTS xmlconf_parts)
  set(xmlconf_arguments
    --suite "${xmlconf_suite_dir}"
    --part "${part}"
    --manifest "${CMAKE_CURRENT_SOURCE_DIR}/entities.txt"
    --expectations "${CMAKE_CURRENT_SOURCE_DIR}/expectations/${part}.txt")
  add_test(NAME xb_xmlconf_${part}
    COMMAND xb_xmlconf_suite ${xmlconf_arguments})
  set_tests_properties(xb_xmlconf_${part} PROPERTIES
    LABELS xml-conformance
    TIMEOUT 3600)
  list(APPEND xmlconf_write_commands
    COMMAND xb_xmlconf_suite ${xmlconf_arguments} --write-expectations)
endforeach()

add_custom_target(xb_xmlconf_write_expectations
  ${xmlconf_write_commands}
  COMMENT "Writing the XML conformance suite expectations files"
  VERBATIM)

# Optional independent comparison. The xb probes run even without libxml2.
find_package(LibXml2 QUIET)
add_executable(xb_xmlconf_names names.cpp)
target_compile_features(xb_xmlconf_names PRIVATE cxx_std_${xb_CXX_STANDARD})
target_link_libraries(xb_xmlconf_names PRIVATE xb::library EXPAT::EXPAT Catch2::Catch2WithMain)
if(LibXml2_FOUND)
  target_link_libraries(xb_xmlconf_names PRIVATE LibXml2::LibXml2)
  target_compile_definitions(xb_xmlconf_names PRIVATE XB_COMPARE_LIBXML2)
endif()
add_test(NAME xb_xmlconf_names COMMAND xb_xmlconf_names)
set_tests_properties(xb_xmlconf_names PROPERTIES LABELS xml-conformance)
