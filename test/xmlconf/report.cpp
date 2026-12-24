#include "report.hpp"

#include <algorithm>
#include <map>
#include <utility>

namespace xb::xmlconf_suite {

  namespace {

    std::size_t
    selected_count(const std::vector<conformance_test>& selected,
                   test_type type) {
      return static_cast<std::size_t>(std::count_if(
          selected.begin(), selected.end(),
          [type](const conformance_test& t) { return t.type == type; }));
    }

    std::string
    type_line(const std::vector<test_result>& results, test_type type) {
      const auto count = count_results(results, type);
      return std::string(to_string(type)) + ": " +
             std::to_string(count.passed) + " as expected, " +
             std::to_string(count.failed) + " not as expected, " +
             std::to_string(count.not_checked) + " not checked\n";
    }

    std::string
    first_line(const std::string& detail) {
      const auto line = detail.substr(0, detail.find('\n'));
      return line.empty() ? "(no detail)" : line;
    }

  } // namespace

  type_count
  count_results(const std::vector<test_result>& results, test_type type) {
    return suite::tally_of(results, [type](const test_result& r) {
      return !r.output && r.type == type;
    });
  }

  std::string
  format_summary(const std::string& part,
                 const std::vector<conformance_test>& selected,
                 const std::vector<test_result>& results,
                 std::size_t known_failures) {
    const auto output =
        suite::tally_of(results, [](const test_result& r) { return r.output; });
    std::string line;
    const auto fallback =
        std::ranges::count_if(results, &test_result::syntax_only);
    if (fallback) line = "syntax only: " + std::to_string(fallback) + "\n";
    std::map<std::string, std::vector<std::string>> failures;
    for (const auto& result : results)
      if (!result.validation_failure.empty())
        failures[first_line(result.validation_failure)].push_back(result.id);
    for (const auto& [reason, ids] : failures) {
      line += "  ";
      if (ids.size() > 1) line += std::to_string(ids.size()) + " cases (";
      line += ids.front();
      for (std::size_t i = 1; i < ids.size(); ++i)
        line += ", " + ids[i];
      if (ids.size() > 1) line += ")";
      line += ": " + reason + "\n";
    }
    if (output.passed + output.failed + output.not_checked)
      line += "output: " + std::to_string(output.passed) + " matched, " +
              std::to_string(output.failed) + " differed, " +
              std::to_string(output.not_checked) + " unchecked\n";
    return "part: " + part + "\n" + "selected: not-wf " +
           std::to_string(selected_count(selected, test_type::not_wf)) +
           ", valid " +
           std::to_string(selected_count(selected, test_type::valid)) +
           ", invalid " +
           std::to_string(selected_count(selected, test_type::invalid)) +
           ", error " +
           std::to_string(selected_count(selected, test_type::error)) +
           " (not run)\n" + type_line(results, test_type::not_wf) +
           type_line(results, test_type::valid) +
           type_line(results, test_type::invalid) + line +
           "known failures: " + std::to_string(known_failures) + "\n";
  }

  std::string
  format_reasons(const std::vector<test_result>& results) {
    std::map<std::string, std::size_t> groups;
    for (const auto& result : results) {
      if (!result.passed()) ++groups[first_line(result.detail)];
    }
    std::vector<std::pair<std::string, std::size_t>> ordered(groups.begin(),
                                                             groups.end());
    std::stable_sort(
        ordered.begin(), ordered.end(),
        [](const auto& a, const auto& b) { return a.second > b.second; });
    std::string text;
    for (const auto& [reason, number] : ordered)
      text += "  " + std::to_string(number) + " " + reason + "\n";
    return text.empty() ? text : "reasons of the mismatches:\n" + text;
  }

} // namespace xb::xmlconf_suite
