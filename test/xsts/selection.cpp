#include "selection.hpp"

#include <algorithm>
#include <vector>

namespace xb::xsts {

  namespace {

    bool
    applies(const version_tokens& version, const configuration& config) {
      return version.empty() ||
             std::any_of(version.begin(), version.end(),
                         [&](const std::string& token) {
                           return config.supported_tokens.count(token) == 1;
                         });
    }

    bool
    applies(const expected_result& expected, const configuration& config) {
      return std::all_of(expected.version.begin(), expected.version.end(),
                         [&](const std::string& token) {
                           return config.supported_tokens.count(token) == 1;
                         });
    }

    bool
    runnable_status(const std::string& status, const configuration& config) {
      return status.empty() || config.runnable_statuses.count(status) == 1;
    }

    std::vector<expected_result>
    applicable_expected(const test_case& test, const configuration& config) {
      std::vector<expected_result> result;
      std::copy_if(test.expected.begin(), test.expected.end(),
                   std::back_inserter(result), [&](const expected_result& e) {
                     return applies(e, config);
                   });
      return result;
    }

    decision
    decide_on_expected(const test_case& test, const configuration& config) {
      const auto candidates = applicable_expected(test, config);
      if (candidates.size() == 1) {
        const auto result = verdict_from_string(candidates.front().validity);
        if (result == verdict::valid || result == verdict::invalid) {
          return run_test{*result};
        } else {
          return skip_test{skip_reason::expected_not_valid_or_invalid};
        }
      } else if (candidates.empty()) {
        return skip_test{skip_reason::no_applicable_expected};
      } else {
        return skip_test{skip_reason::ambiguous_expected};
      }
    }

  } // namespace

  std::string_view
  to_string(skip_reason reason) {
    switch (reason) {
      case skip_reason::test_set_version:
        return "version of the test set";
      case skip_reason::test_group_version:
        return "version of the test group";
      case skip_reason::test_version:
        return "version of the test";
      case skip_reason::status:
        return "status";
      case skip_reason::no_applicable_expected:
        return "no applicable expected result";
      case skip_reason::ambiguous_expected:
        return "more than one applicable expected result";
      case skip_reason::expected_not_valid_or_invalid:
        return "expected result not valid or invalid";
      case skip_reason::no_schema_test:
        return "no schema test in the group";
    }
    return "unknown";
  }

  decision
  select(const test_set& set, const test_group& group, const test_case& test,
         const configuration& config) {
    if (!applies(set.version, config)) {
      return skip_test{skip_reason::test_set_version};
    } else if (!applies(group.version, config)) {
      return skip_test{skip_reason::test_group_version};
    } else if (!applies(test.version, config)) {
      return skip_test{skip_reason::test_version};
    } else if (!runnable_status(test.status, config)) {
      return skip_test{skip_reason::status};
    } else if (!group.schema_test) {
      return skip_test{skip_reason::no_schema_test};
    } else {
      return decide_on_expected(test, config);
    }
  }

} // namespace xb::xsts
