#pragma once
/// @file
/// Runs the test cases through a processor.
///
/// Laws (unit/runner_test.cpp checks them with a fake processor):
///   - run_cases gives, for each test case in order, the result of its
///     schema, then the result of each valid document, then the result of
///     each invalid document.
///   - The expected verdict of a schema is valid for a correct schema and
///     invalid for an incorrect schema.  The expected verdict of a valid
///     document is valid, and of an invalid document invalid.
///   - The actual verdict of a schema is the verdict of load.  The actual
///     verdict of a document is the verdict of check on the loaded schema.
///     It is not_checked when the schema did not load.
///   - run_cases writes the schema of case n to "<work>/case-<n>/schema.rng"
///     and passes resources to load in memory, without writing them to disk.
///   - run_cases throws std::runtime_error, with the path in what(), for a
///     file that it cannot write.

#include "processor.hpp"
#include "spectest.hpp"
#include "suite/result.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace xb::relaxng_suite {

  enum class check_role {
    incorrect_schema,
    correct_schema,
    valid_document,
    invalid_document
  };

  /// The result of one check: the shared result, and the role of the check.
  struct test_result : suite::test_result {
    check_role role = check_role::correct_schema;
  };

  std::vector<test_result>
  run_cases(const std::vector<test_case>& cases, const processor& proc,
            const std::filesystem::path& work);

} // namespace xb::relaxng_suite
