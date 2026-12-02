#pragma once
/// @file
/// The rules that decide which tests of the suite a processor runs, and the
/// result that the suite expects for each one.
///
/// A processor configuration is a set of version tokens and a set of
/// statuses.  The rules come from common/xsts.xsd:
///   - A test set, a test group or a test applies when its version list is
///     empty or has at least one supported token.
///   - An expected element applies when all of its tokens are supported.
///     Exactly one expected element must apply.
/// The rules are generic.  Each processor gives its own configuration
/// (xb_processor.hpp gives the one of xb).
///
/// Laws (unit/selection_test.cpp checks them):
///   - A test with no version tokens at any level, a runnable status and
///     one expected element "valid" or "invalid" without tokens runs with
///     that result.
///   - A version list that has only tokens that are not supported, at any
///     level, skips the test.  The first level that does so names the
///     reason (set, then group, then test).  A token matches only when it
///     is equal to a supported token.
///   - The rules apply in this order: the versions, the status, the schema
///     test of the group, then the expected elements.  The first rule that
///     fails names the reason.
///   - A test in a group without a schema test is skipped.
///   - With n applicable expected elements: n == 0 skips the test
///     (no_applicable_expected), n >= 2 skips it (ambiguous_expected), and
///     n == 1 runs it if the result is "valid" or "invalid".
///   - With config.only_expected_valid, a test that would run with the
///     result "invalid" is skipped (not_for_generated_code).  Each other
///     decision is the same as without it.
///   - The decision does not depend on the order of the tokens in a version
///     list, or on the order of the expected elements.
///   - to_string gives a different, non-empty text for each skip reason.

#include "catalog.hpp"
#include "suite/verdict.hpp"

#include <set>
#include <string>
#include <string_view>
#include <variant>

namespace xb::xsts {

  using suite::verdict;

  struct configuration {
    std::set<std::string> supported_tokens;
    /// The statuses of the tests to run.  A test without a status runs.
    std::set<std::string> runnable_statuses;
    /// Run only the tests whose expected result is valid.  The run of the
    /// generated code needs it: generated code exists only for a schema that
    /// loads, and for an instance that the validator accepts, so a test
    /// whose expected result is invalid does not check the generated code.
    /// The other tests are skipped (skip_reason::not_for_generated_code).
    bool only_expected_valid = false;
  };

  enum class skip_reason {
    test_set_version,
    test_group_version,
    test_version,
    status,
    no_schema_test,
    no_applicable_expected,
    ambiguous_expected,
    expected_not_valid_or_invalid,
    not_for_generated_code,
  };

  std::string_view
  to_string(skip_reason reason);

  struct run_test {
    verdict expected;

    friend bool
    operator==(const run_test&, const run_test&) = default;
  };

  struct skip_test {
    skip_reason reason;

    friend bool
    operator==(const skip_test&, const skip_test&) = default;
  };

  using decision = std::variant<run_test, skip_test>;

  /// Decides if `test` (a test of `group` in `set`) runs in `config`.
  decision
  select(const test_set& set, const test_group& group, const test_case& test,
         const configuration& config);

} // namespace xb::xsts
