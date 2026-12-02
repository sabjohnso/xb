#pragma once
/// @file
/// Compares the results of a run with the expectations file.
///
/// Kinds of difference:
///   - regression: a test failed, and the file has no entry for it with
///     the same verdict.
///   - unexpected_pass: a test passed, and the file has an entry for it.
///   - stale_entry: the file has an entry for a test that did not run.
///
/// Laws (unit/comparison_test.cpp checks them):
///   - compare(r, expectations_from(r, p)) is empty for each r with unique
///     ids and each p.
///   - A change of the actual or the expected verdict of one result in r,
///     after the expectations were made from r, gives exactly one
///     difference, for that result.
///   - Each entry of the file that names no result gives one stale_entry.
///   - compare(r, {}) gives exactly one regression for each result that
///     failed, and nothing else.
///   - The differences come in the order of the results, then the stale
///     entries in the order of their ids.
///   - The detail of a difference is "expected <e>, got <a>", with
///     ": <detail of the result>" when that is not empty.
///   - format_differences gives one line "<kind>: <id>: <detail>" for each
///     difference, in order.

#include "suite/expectations.hpp"
#include "suite/result.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace xb::suite {

  enum class difference_kind { regression, unexpected_pass, stale_entry };

  std::string_view
  to_string(difference_kind kind);

  struct difference {
    std::string id;
    difference_kind kind = difference_kind::regression;
    std::string detail;
  };

  std::vector<difference>
  compare(const std::vector<test_result>& results, const expectations& known);

  template <derived_result R>
  std::vector<difference>
  compare(const std::vector<R>& results, const expectations& known) {
    return compare(plain_results(results), known);
  }

  std::string
  format_differences(const std::vector<difference>& differences);

} // namespace xb::suite
