#pragma once
/// @file
/// The count of the results of a run, by outcome.
///
/// Laws (unit/tally_test.cpp checks them):
///   - tally_of counts the results for which the predicate is true:
///     passed (expected == actual), not_checked (actual is not_checked and
///     the result did not pass), and failed (the other results).
///   - The three counts add up to the number of the results that the
///     predicate selects.  A result with the verdict not_checked is in
///     not_checked only, unless it passed.

#include "suite/result.hpp"

#include <cstddef>
#include <vector>

namespace xb::suite {

  struct tally {
    std::size_t passed = 0;
    std::size_t failed = 0;      ///< The wrong verdict, valid or invalid.
    std::size_t not_checked = 0; ///< The processor could not check.

    friend bool
    operator==(const tally&, const tally&) = default;
  };

  template <typename R, typename Predicate>
  tally
  tally_of(const std::vector<R>& results, Predicate selected) {
    tally count;
    for (const R& result : results) {
      if (selected(result)) {
        if (result.passed()) {
          ++count.passed;
        } else if (result.actual == verdict::not_checked) {
          ++count.not_checked;
        } else {
          ++count.failed;
        }
      }
    }
    return count;
  }

} // namespace xb::suite
