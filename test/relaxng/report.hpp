#pragma once
/// @file
/// The text that xb_relaxng_suite writes for a run.
///
/// Laws (unit/report_test.cpp checks them):
///   - count_results counts, for one role, the results that passed and the
///     results that did not pass.
///   - format_summary gives these lines, in this order:
///       "test cases: <n>"
///       "incorrect schemas: <n> refused, <m> not refused, <j> not checked"
///       "correct schemas: <n> loaded, <m> not loaded, <j> not checked"
///       "valid documents: <n> accepted, <m> refused, <j> not checked"
///       "invalid documents: <n> refused, <m> accepted, <j> not checked"
///       "known failures: <k>"
///     The three numbers of a role line add up to the number of results of
///     that role.  A result with the verdict not_checked is in <j> only.
///   The lines for the differences are the same in each suite driver
///   (suite/comparison.hpp).

#include "runner.hpp"
#include "suite/tally.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace xb::relaxng_suite {

  using role_count = suite::tally;

  role_count
  count_results(const std::vector<test_result>& results, check_role role);

  std::string
  format_summary(std::size_t test_cases,
                 const std::vector<test_result>& results,
                 std::size_t known_failures);

} // namespace xb::relaxng_suite
