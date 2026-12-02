#pragma once
/// @file
/// Runs the tests of one test set through a processor.
///
/// The identifier of a test is "<set id>#<group name>/<test name>".  The set
/// id is the path of the test set document relative to the suite
/// directory, for example "ibmMeta/allGroup.testSet".
///
/// Laws (unit/runner_test.cpp checks them with a fake processor):
///   - Each test of the set is in exactly one of results and skipped, in
///     the order of the set (in each group, the schema test first).
///   - The processor loads the documents of the schema test of a group one
///     time when at least one test of the group runs, and else not.
///   - The actual verdict of a schema test is the verdict of the load.
///   - The actual verdict of an instance test is the verdict of check on
///     the loaded schema.  It is not_checked when the schema did not load,
///     or when the test names no instance document.
///   - run_test_set gives the same report for each number of jobs (the
///     results, the skipped tests and their order).
///   - run_test_sets gives the report of run_test_set for the first set,
///     followed by the report of the second set, and so on, for each number
///     of jobs.  It runs the groups of all the sets in one parallel loop.
///   - run_test_set throws std::invalid_argument when two tests of the set
///     have the same id (for example group "a/b" with test "c", and group
///     "a" with test "b/c"), because the expectations file uses the ids.

#include "catalog.hpp"
#include "processor.hpp"
#include "selection.hpp"
#include "suite/result.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace xb::xsts {

  using suite::test_result;

  struct skipped_test {
    std::string id;
    skip_reason reason = skip_reason::status;
  };

  struct run_report {
    std::vector<test_result> results;
    std::vector<skipped_test> skipped;
  };

  std::string
  test_id(std::string_view set_id, const test_group& group,
          const test_case& test);

  /// A parsed test set, and its id (the path of the test set document
  /// relative to the suite directory).
  struct identified_test_set {
    std::string id;
    test_set set;
  };

  /// Runs the groups of all the sets in one parallel loop, `jobs` groups at
  /// the same time, whichever set they belong to.  A thread that has no
  /// group left in one set takes a group of the next set, so no thread waits
  /// for the slowest group of a set.  Each group has its own local report,
  /// and the reports are appended in the order of the sets and, in a set,
  /// of the groups, so the result does not depend on `jobs`.  The processor
  /// must allow calls to load and check from several threads when jobs > 1.
  /// It throws std::invalid_argument when two tests of all the sets have the
  /// same id (also in two sets with the same set id), before it runs a test.
  run_report
  run_test_sets(const std::vector<identified_test_set>& sets,
                const configuration& config, const processor& proc,
                std::size_t jobs = 1);

  /// Runs the groups of one set: run_test_sets of the one set.
  run_report
  run_test_set(const test_set& set, std::string_view set_id,
               const configuration& config, const processor& proc,
               std::size_t jobs = 1);

} // namespace xb::xsts
