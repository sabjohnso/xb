#include "report.hpp"

#include <algorithm>
#include <map>

namespace xb::xsts {

  namespace {

    std::size_t
    passed_count(const run_report& report) {
      return static_cast<std::size_t>(
          std::count_if(report.results.begin(), report.results.end(),
                        [](const test_result& r) { return r.passed(); }));
    }

    std::map<std::string_view, std::size_t>
    skips_by_reason(const run_report& report) {
      std::map<std::string_view, std::size_t> skips;
      for (const auto& s : report.skipped)
        ++skips[to_string(s.reason)];
      return skips;
    }

  } // namespace

  std::string
  format_summary(std::string_view contributor, const run_report& report,
                 std::size_t known_failures) {
    std::string text = std::string(contributor) + ": " +
                       std::to_string(report.results.size()) + " tests, " +
                       std::to_string(passed_count(report)) + " passed, " +
                       std::to_string(known_failures) + " known failures, " +
                       std::to_string(report.skipped.size()) + " skipped\n";
    const auto unsupported = std::count_if(
        report.results.begin(), report.results.end(), [](const test_result& r) {
          return r.actual == verdict::not_checked &&
                 r.detail.starts_with("unsupported schema: ");
        });
    if (unsupported)
      text += "  unsupported schemas: " + std::to_string(unsupported) + "\n";
    for (const auto& [reason, count] : skips_by_reason(report))
      text += "  skipped, " + std::string(reason) + ": " +
              std::to_string(count) + "\n";
    return text;
  }

} // namespace xb::xsts
