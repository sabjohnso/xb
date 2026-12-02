#include "suite/comparison.hpp"

#include <optional>
#include <set>

namespace xb::suite {

  namespace {

    std::string
    describe(const test_result& result) {
      std::string text = "expected " + std::string(to_string(result.expected)) +
                         ", got " + std::string(to_string(result.actual));
      if (!result.detail.empty()) text += ": " + result.detail;
      return text;
    }

    // The difference for one result, if there is one.
    std::optional<difference>
    compare_one(const test_result& result, const expectations& known) {
      const auto entry = known.find(result.id);
      const bool listed = entry != known.end();
      if (result.passed() && listed) {
        return difference{result.id, difference_kind::unexpected_pass,
                          describe(result)};
      } else if (!result.passed() &&
                 (!listed || entry->second.actual != result.actual)) {
        return difference{result.id, difference_kind::regression,
                          describe(result)};
      } else {
        return std::nullopt;
      }
    }

  } // namespace

  std::string_view
  to_string(difference_kind kind) {
    if (kind == difference_kind::regression) {
      return "regression";
    } else if (kind == difference_kind::unexpected_pass) {
      return "unexpected pass";
    } else {
      return "stale entry";
    }
  }

  std::vector<difference>
  compare(const std::vector<test_result>& results, const expectations& known) {
    std::vector<difference> differences;
    std::set<std::string_view> ran;
    for (const auto& result : results) {
      ran.insert(result.id);
      if (auto d = compare_one(result, known)) differences.push_back(*d);
    }
    for (const auto& [id, failure] : known) {
      if (ran.count(id) == 0)
        differences.push_back({id, difference_kind::stale_entry,
                               "the file lists a test that did not run"});
    }
    return differences;
  }

  std::string
  format_differences(const std::vector<difference>& differences) {
    std::string text;
    for (const auto& d : differences)
      text +=
          std::string(to_string(d.kind)) + ": " + d.id + ": " + d.detail + "\n";
    return text;
  }

} // namespace xb::suite
