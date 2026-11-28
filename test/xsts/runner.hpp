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
///   - run_test_set throws std::invalid_argument when two tests of the set
///     have the same id (for example group "a/b" with test "c", and group
///     "a" with test "b/c"), because the expectations file uses the ids.

#include "catalog.hpp"
#include "processor.hpp"
#include "selection.hpp"
#include "verdict.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace xb::xsts {

  struct test_result {
    std::string id;
    verdict expected = verdict::valid;
    verdict actual = verdict::not_checked;
    std::string detail;

    bool
    passed() const {
      return expected == actual;
    }
  };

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

  run_report
  run_test_set(const test_set& set, std::string_view set_id,
               const configuration& config, const processor& proc);

} // namespace xb::xsts
