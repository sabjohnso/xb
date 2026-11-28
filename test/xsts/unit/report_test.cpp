// Laws of the report text (report.hpp).

#include "report.hpp"

#include "xsts_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <map>
#include <string>
#include <vector>

using namespace xb::xsts;
using namespace xb::xsts::testing;

namespace {

  const std::vector<skip_reason> all_reasons = {
      skip_reason::test_set_version,
      skip_reason::test_group_version,
      skip_reason::test_version,
      skip_reason::status,
      skip_reason::no_schema_test,
      skip_reason::no_applicable_expected,
      skip_reason::ambiguous_expected,
      skip_reason::expected_not_valid_or_invalid,
  };

  rc::Gen<run_report>
  gen_run_report() {
    return rc::gen::exec([] {
      run_report report;
      report.results = *gen_results();
      const auto skips = *rc::gen::inRange(0, 12);
      for (int i = 0; i < skips; ++i)
        report.skipped.push_back(
            {"s" + std::to_string(i), *rc::gen::elementOf(all_reasons)});
      return report;
    });
  }

  // The lines of `text`, without their line feeds.  The text ends with a
  // line feed.
  std::vector<std::string>
  lines_of(const std::string& text) {
    std::vector<std::string> lines;
    std::size_t start = 0;
    for (auto end = text.find('\n'); end != std::string::npos;
         end = text.find('\n', start)) {
      lines.push_back(text.substr(start, end - start));
      start = end + 1;
    }
    return lines;
  }

} // namespace

TEST_CASE("The summary agrees with the counts of the report",
          "[xsts][report]") {
  CHECK(rc::check([] {
    const auto report = *gen_run_report();
    const auto known = *rc::gen::inRange<std::size_t>(0, 100);
    std::size_t passed = 0;
    for (const auto& r : report.results)
      if (r.passed()) ++passed;
    std::map<std::string, std::size_t> skips; // in the order of the text
    for (const auto& s : report.skipped)
      ++skips[std::string(to_string(s.reason))];

    const auto text = format_summary("c", report, known);
    RC_ASSERT(text.back() == '\n');
    const auto lines = lines_of(text);
    RC_ASSERT(lines.size() == 1 + skips.size());
    RC_ASSERT(lines[0] ==
              "c: " + std::to_string(report.results.size()) + " tests, " +
                  std::to_string(passed) + " passed, " + std::to_string(known) +
                  " known failures, " + std::to_string(report.skipped.size()) +
                  " skipped");
    std::size_t at = 1;
    for (const auto& [reason, count] : skips)
      RC_ASSERT(lines[at++] ==
                "  skipped, " + reason + ": " + std::to_string(count));
  }));
}

TEST_CASE("The differences give one line each, in order", "[xsts][report]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto differences = compare(results, {});
    const auto lines = lines_of(format_differences(differences));
    RC_ASSERT(lines.size() == differences.size());
    for (std::size_t i = 0; i < lines.size(); ++i)
      RC_ASSERT(lines[i] == std::string(to_string(differences[i].kind)) + ": " +
                                differences[i].id + ": " +
                                differences[i].detail);
  }));
}

TEST_CASE("The summary gives the counts and the skips by reason",
          "[xsts][report]") {
  run_report report;
  report.results = {{"a", verdict::valid, verdict::valid, ""},
                    {"b", verdict::valid, verdict::invalid, ""},
                    {"c", verdict::invalid, verdict::invalid, ""}};
  report.skipped = {{"d", skip_reason::status},
                    {"e", skip_reason::test_version},
                    {"f", skip_reason::status}};
  CHECK(format_summary("ms", report, 1) ==
        "ms: 3 tests, 2 passed, 1 known failures, 3 skipped\n"
        "  skipped, status: 2\n"
        "  skipped, version of the test: 1\n");
}

TEST_CASE("A summary without skips is one line", "[xsts][report]") {
  CHECK(format_summary("x", run_report{}, 0) ==
        "x: 0 tests, 0 passed, 0 known failures, 0 skipped\n");
}

TEST_CASE("Each difference is one line", "[xsts][report]") {
  CHECK(format_differences({{"a", difference_kind::regression, "d1"},
                            {"b", difference_kind::stale_entry, "d2"}}) ==
        "regression: a: d1\n"
        "stale entry: b: d2\n");
  CHECK(format_differences({}).empty());
}
