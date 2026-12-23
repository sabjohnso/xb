#pragma once
/// @file
/// The text that xb_xmlconf_suite writes for a run.
///
/// Laws (unit/report_test.cpp checks them):
///   - count_results counts, for one type, the results that passed (as
///     expected), the results that did not pass with the verdict valid or
///     invalid (not as expected), and the results with the verdict
///     not_checked.  The three numbers add up to the number of results of the
///     type.
///   - format_summary gives these lines, in this order:
///       "part: <part>"
///       "selected: not-wf <n>, valid <n>, invalid <n>, error <n> (not run)"
///       "not-wf: <n> as expected, <m> not as expected, <j> not checked"
///       "valid: <n> as expected, <m> not as expected, <j> not checked"
///       "invalid: <n> as expected, <m> not as expected, <j> not checked"
///       optional counts of syntax-only fallbacks and output checks
///       "known failures: <k>"
///   - format_reasons is empty when all results passed.  Otherwise it is the
///     line "reasons of the mismatches:", and one line "  <n> <reason>" for
///     each first line of the details of the results that did not pass, with
///     the number of the results.  The reason of an empty detail is
///     "(no detail)".  The lines are in the order of falling number, then
///     of the reason.
///   The lines for the differences are the same in each suite driver
///   (suite/comparison.hpp).

#include "catalog.hpp"
#include "runner.hpp"
#include "suite/tally.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace xb::xmlconf_suite {

  /// passed is "as expected", and failed is "not as expected".
  using type_count = suite::tally;

  type_count
  count_results(const std::vector<test_result>& results, test_type type);

  std::string
  format_summary(const std::string& part,
                 const std::vector<conformance_test>& selected,
                 const std::vector<test_result>& results,
                 std::size_t known_failures);

  std::string
  format_reasons(const std::vector<test_result>& results);

} // namespace xb::xmlconf_suite
