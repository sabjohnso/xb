cmake_minimum_required(VERSION 3.21)

project(xb VERSION 0.18.0 LANGUAGES C CXX)

option(xb_BUILD_TESTING "Build the xb tests" ${PROJECT_IS_TOP_LEVEL})
option(xb_BUILD_EXAMPLES "Build the xb examples" ${PROJECT_IS_TOP_LEVEL})
option(xb_BUILD_INTEGRATION_TESTS "Build the xb integration tests" OFF)
option(xb_BUILD_DOCS "Build the documentation site" OFF)
option(xb_BUILD_FUZZERS "Build the libFuzzer-based fuzz harnesses" OFF)
option(xb_BUILD_XSTS
  "Build the W3C XML Schema Test Suite (XSTS) conformance run (test/xsts).\
 The configure downloads the pinned suite unless xb_XSTS_SOURCE_DIR names a\
 local copy."
  OFF)
option(xb_FEATURE_COVERAGE
  "Add the CTest test xb_feature_coverage_gate and the target\
 xb_feature_coverage_write (scripts/feature_coverage.py).  The tests that\
 have a function label then run their executable under ctest, so that the\
 feature log records the documents that they read."
  OFF)
option(xb_BUILD_RELAX_NG_SUITE
  "Build the RELAX NG test suite of James Clark (spectest.xml) conformance\
 run (test/relaxng).  The configure downloads the pinned file unless\
 xb_RELAX_NG_SPECTEST_FILE names a local copy."
  OFF)
set(xb_RELAX_NG_SPECTEST_FILE "" CACHE FILEPATH
  "A local copy of spectest.xml of the RELAX NG test suite.  Empty: download\
 the pinned file.")
set(xb_XSTS_SOURCE_DIR "" CACHE PATH
  "A local copy of the W3C XML Schema Test Suite.  Empty: download the\
 pinned archive.")
option(xb_BUILD_XML_CONFORMANCE
  "Build the W3C XML Conformance Test Suite (xmlts20130923) run for the DTD\
 support (test/xmlconf).  The configure downloads the pinned archive unless\
 xb_XML_CONFORMANCE_SOURCE_DIR names a local copy."
  OFF)
set(xb_XML_CONFORMANCE_SOURCE_DIR "" CACHE PATH
  "A local copy of the directory xmlconf of the W3C XML Conformance Test\
 Suite (the directory that holds xmlconf.xml).  Empty: download the pinned\
 archive.")
if(xb_BUILD_XSTS AND NOT xb_BUILD_TESTING)
  message(WARNING
    "xb_BUILD_XSTS is ON but xb_BUILD_TESTING is OFF, so the XSTS run is not "
    "built.  Set xb_BUILD_TESTING=ON to build it.")
endif()
option(xb_USE_RE2
  "Use RE2 for pattern matching that would otherwise use std::regex.\
 Provides linear-time matching and avoids catastrophic backtracking on\
 hostile patterns or inputs.  RE2 is taken from find_package or\
 pkg-config when present, and built from pinned sources otherwise."
  ON)
option(xb_FETCH_RE2
  "Build RE2 and Abseil from pinned sources when no system RE2 is found.\
 Turn OFF for builds that must not reach the network; the configure then\
 fails instead, and -Dxb_USE_RE2=OFF selects the std::regex fallback."
  ON)
set(xb_CXX_STANDARD 20 CACHE STRING "C++ standard for xb")

include(GNUInstallDirs)
set(xb_INSTALL_BINDIR ${CMAKE_INSTALL_BINDIR})
set(xb_INSTALL_LIBDIR ${CMAKE_INSTALL_LIBDIR})
set(xb_INSTALL_INCLUDEDIR ${CMAKE_INSTALL_INCLUDEDIR})
set(xb_INSTALL_DATADIR ${CMAKE_INSTALL_DATADIR})
set(xb_INSTALL_CONFDIR ${xb_INSTALL_LIBDIR}/cmake/xb-${PROJECT_VERSION})

list(INSERT CMAKE_MODULE_PATH 0 ${PROJECT_SOURCE_DIR}/cmake)
include(xb_deps)

# GCC 12–13 emit a false -Wmaybe-uninitialized for std::variant containing
# std::unique_ptr at -O2/-O3 (particle::term_type).  Fixed upstream in GCC 14.
# https://gcc.gnu.org/bugzilla/show_bug.cgi?id=80635
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
   AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 12
   AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
  add_compile_options(-Wno-maybe-uninitialized)
endif()

# GCC 12–14 emit a false -Wstringop-overflow on
# std::vector<std::byte>::insert() under -O3 + -D_FORTIFY_SOURCE=3.  The
# FORTIFY=3 path enables additional interprocedural analysis whose range
# tracking degrades for byte-typed vectors and reports a non-existent
# overflow into the freshly-allocated insertion region.  Affects xb here
# in mime_multipart::serialize_multipart but is broadly reported on
# vector<byte> code.  Re-evaluate when bumping to GCC 15+.
# https://gcc.gnu.org/bugzilla/show_bug.cgi?id=110014
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU"
   AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 12
   AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 15)
  add_compile_options(-Wno-stringop-overflow)
endif()

add_subdirectory(src)

include(${PROJECT_SOURCE_DIR}/cmake/xbGenerateCpp.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/xbAddLibrary.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/xbFetchSchemas.cmake)
include(${PROJECT_SOURCE_DIR}/cmake/xbGenerateTestVectors.cmake)

if(xb_BUILD_TESTING)
  # FindCURL.cmake in cmake_utilities force-sets BUILD_TESTING OFF.
  # Restore it here so xb's tests are registered (third-party deps have
  # already been configured with BUILD_TESTING OFF, so their tests stay off).
  set(BUILD_TESTING ON CACHE BOOL "" FORCE)
  include(CTest)
  add_subdirectory(test)
endif()

if(xb_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()

if(xb_BUILD_DOCS)
  add_subdirectory(docs)
endif()

install(FILES schema/xb-typemap.xsd
  DESTINATION ${xb_INSTALL_DATADIR}/xb/schema)

include(${PROJECT_SOURCE_DIR}/cmake/xb_sbom.cmake)

install(EXPORT xb_EXPORTS
  NAMESPACE xb::
  FILE xb-exports.cmake
  DESTINATION ${xb_INSTALL_CONFDIR})

install(FILES cmake/xbGenerateCpp.cmake cmake/xbAddLibrary.cmake cmake/xbFetchSchemas.cmake
  cmake/xbCopyIfDifferent.cmake cmake/xbGenerateTestVectors.cmake
  DESTINATION ${xb_INSTALL_CONFDIR})

configure_file(xb-config.cmake.in xb-config.cmake @ONLY)
install(FILES ${PROJECT_BINARY_DIR}/xb-config.cmake
  DESTINATION ${xb_INSTALL_CONFDIR})
