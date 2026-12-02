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
  driver.cpp
  report.cpp
  runner.cpp
  selection.cpp)
target_include_directories(xb_xsts_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(xb_xsts_core PUBLIC xb_suite_common PRIVATE xb::library)
target_compile_features(xb_xsts_core PUBLIC cxx_std_${xb_CXX_STANDARD})

# xb_xsts_xb is the processor that uses the validator of xb.  The xb headers
# are private to the two libraries, so a test of the driver cannot include
# them.
add_library(xb_xsts_xb STATIC
  schema_loader.cpp
  xb_processor.cpp)
target_link_libraries(xb_xsts_xb PUBLIC xb_xsts_core
  PRIVATE xb_suite_grammar xb::library)

# xb_xsts_codegen is the processor that checks the generated code.  It
# compiles the generated code with the toolchain that the executable gives
# (codegen_toolchain.hpp): the library does not choose the compiler.  The
# compile definitions of the toolchain are on the executables.
add_library(xb_xsts_codegen STATIC
  codegen_processor.cpp
  program_source.cpp
  subprocess.cpp
  toolchain.cpp)
target_link_libraries(xb_xsts_codegen PUBLIC xb_xsts_core
  PRIVATE xb_xsts_xb xb_suite_grammar xb::library)

# The library files of a target and, recursively, of its link dependencies.
# A static library of xb does not carry its dependencies into a command line
# that does not use CMake, so the toolchain lists them.
function(xsts_library_files target out_files)
  set(files)
  if(TARGET ${target})
    get_target_property(type ${target} TYPE)
    if(type MATCHES "^(STATIC|SHARED|MODULE|UNKNOWN)_LIBRARY$")
      list(APPEND files "$<TARGET_FILE:${target}>")
    endif()
    get_target_property(dependencies ${target} INTERFACE_LINK_LIBRARIES)
    foreach(dependency IN LISTS dependencies)
      if(dependency MATCHES "^\\$<LINK_ONLY:(.*)>$")
        set(dependency "${CMAKE_MATCH_1}")
      endif()
      if(TARGET ${dependency})
        xsts_library_files(${dependency} nested)
        list(APPEND files ${nested})
      elseif(dependency MATCHES "^(-l|/)")
        list(APPEND files "${dependency}")
      endif()
    endforeach()
  endif()
  list(REMOVE_DUPLICATES files)
  set(${out_files} "${files}" PARENT_SCOPE)
endfunction()

# The libraries that xb::library needs are the files of its
# INTERFACE_LINK_LIBRARIES, recursively.  This build does not name them.  The
# file of xb::library itself is the library file of the toolchain.
xsts_library_files(xb::library xsts_link_libraries)
list(REMOVE_ITEM xsts_link_libraries "$<TARGET_FILE:xb::library>")
set(xsts_link_initializers)
foreach(library IN LISTS xsts_link_libraries)
  string(APPEND xsts_link_initializers "      R\"xb_xsts(${library})xb_xsts\",\n")
endforeach()

# The toolchain of this build: the compiler, the headers, the library file and
# the language standard of xb, and the libraries that it needs.  The header
# holds the values as C++ initializers (no preprocessor macro).  file(GENERATE)
# and not configure_file, because the library file depends on the
# configuration, and the generator expressions must be evaluated.
set(xsts_toolchain_dir
  "${CMAKE_CURRENT_BINARY_DIR}/generated/$<CONFIG>")
file(GENERATE
  OUTPUT "${xsts_toolchain_dir}/xsts_toolchain_values.hpp"
  CONTENT "#pragma once
// Generated by test/xsts/CMakeLists.txt.  Do not edit.

#include \"toolchain.hpp\"

namespace xb::xsts {

  /// The toolchain that CMake gives to this build.
  inline toolchain
  generated_toolchain() {
    toolchain tools;
    tools.compiler = R\"xb_xsts(${CMAKE_CXX_COMPILER})xb_xsts\";
    tools.include_dir = R\"xb_xsts(${PROJECT_SOURCE_DIR}/src/include)xb_xsts\";
    tools.library_file = R\"xb_xsts($<TARGET_FILE:xb::library>)xb_xsts\";
    tools.language_standard = \"c++${xb_CXX_STANDARD}\";
    tools.link_libraries = {
${xsts_link_initializers}    };
    return tools;
  }

} // namespace xb::xsts
")
set(xsts_toolchain_include_dirs "${xsts_toolchain_dir}")

add_executable(xb_xsts_unit_test
  unit/arguments_test.cpp
  unit/catalog_test.cpp
  unit/codegen_processor_test.cpp
  unit/driver_test.cpp
  unit/program_build_test.cpp
  unit/program_source_test.cpp
  unit/report_test.cpp
  unit/runner_test.cpp
  unit/schema_loader_test.cpp
  unit/selection_test.cpp
  unit/subprocess_test.cpp
  unit/toolchain_test.cpp
  unit/xb_processor_test.cpp)
target_link_libraries(xb_xsts_unit_test PRIVATE
  Catch2::Catch2WithMain rapidcheck xb_xsts_xb xb_xsts_codegen xb::library)
target_compile_definitions(xb_xsts_unit_test PRIVATE
  XB_XSTS_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/unit/data")
target_include_directories(xb_xsts_unit_test PRIVATE
  ${xsts_toolchain_include_dirs})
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

# --- The conformance run of the generated code --------------------------------
#
# xb_xsts_codegen runs the same tests through the code that xb generates:
# each schema test that loads is generated, compiled and linked, and each
# instance that the validator accepts is read, written and read again.  The
# run is slow: it starts the compiler for each schema test.  CTest gets one
# test for each contributor, with the label "xsts-codegen".  Use
# "ctest -LE xsts" to leave out the validator run, and "ctest -LE xsts-codegen"
# to leave out this run.  After a change that makes the generated code pass or
# fail other tests, write the expectations files again, and examine the diff
# before you commit it:
#
#   cmake --build <build> --config <config> --target xb_xsts_codegen_write_expectations

add_executable(xb_xsts_codegen_run codegen_main.cpp)
target_link_libraries(xb_xsts_codegen_run PRIVATE xb_xsts_codegen xb_xsts_xb)
target_include_directories(xb_xsts_codegen_run PRIVATE
  ${xsts_toolchain_include_dirs})

set(xsts_codegen_expectations_dir
  "${CMAKE_CURRENT_SOURCE_DIR}/expectations-codegen")
set(xsts_codegen_write_commands)
foreach(contributor IN LISTS xsts_contributors)
  set(xsts_codegen_arguments
    --suite "${xsts_suite_dir}"
    --contributor "${contributor}"
    --expectations "${xsts_codegen_expectations_dir}/${contributor}.txt")
  add_test(NAME xb_xsts_codegen_${contributor}
    COMMAND xb_xsts_codegen_run ${xsts_codegen_arguments})
  set_tests_properties(xb_xsts_codegen_${contributor} PROPERTIES
    LABELS xsts-codegen
    TIMEOUT 28800)
  list(APPEND xsts_codegen_write_commands
    COMMAND xb_xsts_codegen_run ${xsts_codegen_arguments} --write-expectations)
endforeach()

add_custom_target(xb_xsts_codegen_write_expectations
  ${xsts_codegen_write_commands}
  COMMENT "Writing the XSTS expectations files of the generated code"
  VERBATIM)
