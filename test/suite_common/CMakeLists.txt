# The code that the three suite drivers share (XSTS, RELAX NG, XML
# conformance): the verdict, the result of a test, file I/O, the expectations
# file, the comparison with it, the command-line flags, the parallel loop and
# the end of a run.  Each suite keeps its catalog reader, its processor and
# the wording of its report.  test/CMakeLists.txt adds this directory when one
# of the suites is on.

find_package(Threads REQUIRED)

add_library(xb_suite_common STATIC
  suite/comparison.cpp
  suite/expectations.cpp
  suite/file_io.cpp
  suite/finish.cpp
  suite/flags.cpp
  suite/parallel.cpp)
target_include_directories(xb_suite_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(xb_suite_common PUBLIC Threads::Threads)
target_compile_features(xb_suite_common PUBLIC cxx_std_${xb_CXX_STANDARD})

# xb_suite_grammar is the one library of the shared code that knows the
# validator of xb: the verdict on the text of a document.
add_library(xb_suite_grammar STATIC suite/grammar_check.cpp)
target_link_libraries(xb_suite_grammar PUBLIC xb_suite_common
  PRIVATE xb::library)

add_executable(xb_suite_common_unit_test
  unit/comparison_test.cpp
  unit/expectations_test.cpp
  unit/file_io_test.cpp
  unit/finish_test.cpp
  unit/flags_test.cpp
  unit/grammar_check_test.cpp
  unit/parallel_test.cpp
  unit/tally_test.cpp
  unit/verdict_test.cpp)
target_link_libraries(xb_suite_common_unit_test PRIVATE
  Catch2::Catch2WithMain rapidcheck xb_suite_grammar xb::library)
target_compile_definitions(xb_suite_common_unit_test PRIVATE
  XB_SUITE_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/unit/data")
ctest_deps_add_test(NAME xb_suite_common_unit_test
                    TARGET xb_suite_common_unit_test)
