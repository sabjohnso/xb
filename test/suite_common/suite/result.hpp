#pragma once
/// @file
/// The outcome of one check and the result of one test, as the three suite
/// drivers record them.
///
/// A suite that records more about a test (for example the role of a check)
/// derives its own result type from test_result.  The functions of the shared
/// library take a vector of test_result, or a vector of a derived type; a
/// vector of a derived type is read through plain_results, which keeps only
/// the base part.

#include "suite/verdict.hpp"

#include <concepts>
#include <string>
#include <vector>

namespace xb::suite {

  struct check_outcome {
    verdict result = verdict::not_checked;
    std::string detail; ///< Why the result is not valid, or empty.
  };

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

  /// A result type that derives from test_result and is not test_result.
  template <typename R>
  concept derived_result =
      std::derived_from<R, test_result> && !std::same_as<R, test_result>;

  /// The base parts of the results, in the same order.
  template <derived_result R>
  std::vector<test_result>
  plain_results(const std::vector<R>& results) {
    return std::vector<test_result>(results.begin(), results.end());
  }

} // namespace xb::suite
