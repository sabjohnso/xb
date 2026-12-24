// Behavior of the summary, the reasons and the differences (report.hpp).

#include "report.hpp"

#include "testing/summary_text.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

namespace {

  using namespace xb::xmlconf_suite;

  test_result
  result(test_type type, verdict expected, verdict actual,
         std::string detail = "") {
    test_result r;
    r.id = "x";
    r.type = type;
    r.expected = expected;
    r.actual = actual;
    r.detail = std::move(detail);
    return r;
  }

  conformance_test
  selected(test_type type) {
    conformance_test t;
    t.type = type;
    return t;
  }

  const std::vector<test_result> sample{
      result(test_type::not_wf, verdict::invalid, verdict::invalid),
      result(test_type::not_wf, verdict::invalid, verdict::valid),
      result(test_type::valid, verdict::valid, verdict::valid),
      result(test_type::valid, verdict::valid, verdict::invalid, "bad\nmore"),
      result(test_type::valid, verdict::valid, verdict::not_checked, "none"),
      result(test_type::valid, verdict::valid, verdict::invalid, "bad"),
      result(test_type::invalid, verdict::invalid, verdict::invalid)};

} // namespace

TEST_CASE("count_results counts the three outcomes of a type",
          "[xmlconf][report]") {
  CHECK(count_results(sample, test_type::not_wf) == type_count{1, 1, 0});
  CHECK(count_results(sample, test_type::valid) == type_count{1, 2, 1});
  CHECK(count_results(sample, test_type::invalid) == type_count{1, 0, 0});
}

TEST_CASE("the summary has the selected tests and one line for each type",
          "[xmlconf][report]") {
  const std::vector<conformance_test> tests{
      selected(test_type::not_wf),  selected(test_type::not_wf),
      selected(test_type::valid),   selected(test_type::valid),
      selected(test_type::valid),   selected(test_type::valid),
      selected(test_type::invalid), selected(test_type::error)};
  CHECK(format_summary("alpha", tests, sample, 3) ==
        "part: alpha\n"
        "selected: not-wf 2, valid 4, invalid 1, error 1 (not run)\n"
        "not-wf: 1 as expected, 1 not as expected, 0 not checked\n"
        "valid: 1 as expected, 2 not as expected, 1 not checked\n"
        "invalid: 1 as expected, 0 not as expected, 0 not checked\n"
        "known failures: 3\n");
}

namespace {

  using xb::suite::testing::lines_of;
  using xb::suite::testing::numbers_in;

  const std::vector<test_type> types{test_type::not_wf, test_type::valid,
                                     test_type::invalid, test_type::error};

  rc::Gen<std::vector<test_result>>
  gen_results() {
    return rc::gen::container<std::vector<test_result>>(rc::gen::exec([] {
      test_result r;
      r.id = "x";
      r.type = *rc::gen::elementOf(types);
      r.expected = *rc::gen::element(verdict::valid, verdict::invalid);
      r.actual = *rc::gen::element(verdict::valid, verdict::invalid,
                                   verdict::not_checked);
      r.detail = *rc::gen::element<std::string>("", "a", "b", "c", "a\nmore",
                                                "b\nmore\nand more", "\nb");
      return r;
    }));
  }

  std::string
  reason_of(const std::string& detail) {
    const auto first = detail.substr(0, detail.find('\n'));
    return first.empty() ? "(no detail)" : first;
  }

} // namespace

TEST_CASE("the three counts of a type add up to its results, and a passed "
          "result is only in the first",
          "[xmlconf][report][property]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    std::size_t all = 0;
    for (const auto type : types) {
      const auto count = count_results(results, type);
      std::size_t in_type = 0;
      std::size_t passed = 0;
      std::size_t not_checked = 0;
      for (const auto& r : results) {
        if (r.type == type) {
          ++in_type;
          passed += r.expected == r.actual;
          not_checked += r.actual == verdict::not_checked;
        }
      }
      RC_ASSERT(count.passed + count.failed + count.not_checked == in_type);
      RC_ASSERT(count.passed == passed);
      // The expected verdict is never not_checked, so each result with the
      // actual verdict not_checked is not a pass.
      RC_ASSERT(count.not_checked == not_checked);
      all += in_type;
    }
    RC_ASSERT(all == results.size());
  }));
}

TEST_CASE("the reasons add up to the failures, fall in number, and keep the "
          "order of the reasons for the same number",
          "[xmlconf][report][property]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    std::map<std::string, std::size_t> expected;
    std::size_t failures = 0;
    for (const auto& r : results) {
      if (!r.passed()) {
        ++expected[reason_of(r.detail)];
        ++failures;
      }
    }
    const auto lines = lines_of(format_reasons(results));
    if (failures == 0) {
      RC_ASSERT(lines.empty());
    } else {
      RC_ASSERT(lines.front() == "reasons of the mismatches:");
      std::size_t sum = 0;
      std::size_t previous_number = 0;
      std::string previous_reason;
      std::map<std::string, std::size_t> shown;
      for (std::size_t i = 1; i < lines.size(); ++i) {
        RC_ASSERT(lines[i].rfind("  ", 0) == 0U);
        const auto number =
            numbers_in(lines[i].substr(2, lines[i].find(' ', 2) - 2));
        RC_ASSERT(number.size() == 1U);
        const auto reason = lines[i].substr(lines[i].find(' ', 2) + 1);
        shown[reason] = number.front();
        sum += number.front();
        if (i > 1) {
          RC_ASSERT(number.front() <= previous_number);
          if (number.front() == previous_number)
            RC_ASSERT(previous_reason < reason);
        }
        previous_number = number.front();
        previous_reason = reason;
      }
      RC_ASSERT(sum == failures);
      RC_ASSERT(shown == expected);
    }
  }));
}

TEST_CASE("the summary shows the counts of count_results and of the "
          "selected tests",
          "[xmlconf][report][property]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    std::vector<conformance_test> tests;
    for (const auto type :
         *rc::gen::container<std::vector<test_type>>(rc::gen::elementOf(types)))
      tests.push_back(selected(type));
    const auto known = *rc::gen::inRange<std::size_t>(0, 500);
    const auto lines = lines_of(format_summary("part", tests, results, known));
    RC_ASSERT(lines.size() == 6U);
    RC_ASSERT(lines[0] == "part: part");
    std::vector<std::size_t> selected_counts;
    for (const auto type : types)
      selected_counts.push_back(static_cast<std::size_t>(std::count_if(
          tests.begin(), tests.end(),
          [type](const conformance_test& t) { return t.type == type; })));
    RC_ASSERT(numbers_in(lines[1]) == selected_counts);
    for (std::size_t i = 0; i < 3; ++i) {
      const auto count = count_results(results, types[i]);
      RC_ASSERT(numbers_in(lines[i + 2]) ==
                (std::vector<std::size_t>{count.passed, count.failed,
                                          count.not_checked}));
    }
    RC_ASSERT(numbers_in(lines[5]) == std::vector<std::size_t>{known});
  }));
}

TEST_CASE("the reasons group the mismatches by the first line of the detail",
          "[xmlconf][report]") {
  CHECK(format_reasons(sample) == "reasons of the mismatches:\n"
                                  "  2 bad\n"
                                  "  1 (no detail)\n"
                                  "  1 none\n");
  CHECK(format_reasons({}).empty());
}

TEST_CASE("output and syntax-only checks are visible without changing validity "
          "totals") {
  auto results = sample;
  results[2].syntax_only = true;
  for (const auto actual :
       {verdict::valid, verdict::invalid, verdict::not_checked}) {
    results.push_back(result(test_type::valid, verdict::valid, actual));
    results.back().output = true;
  }
  CHECK(count_results(results, test_type::valid) ==
        count_results(sample, test_type::valid));
  const auto summary = format_summary("alpha", {}, results, 0);
  CHECK(summary.find("syntax only: 1") != std::string::npos);
  CHECK(summary.find("output: 1 matched, 1 differed, 1 unchecked") !=
        std::string::npos);
}

TEST_CASE("syntax success keeps the validation diagnostic in the summary") {
  auto r = result(test_type::valid, verdict::valid, verdict::valid);
  r.syntax_only = true;
  r.validation_failure = "cannot read the DTD: parse: failed";
  CHECK(format_summary("part", {selected(test_type::valid)}, {r}, 0)
            .find("x: " + r.validation_failure) != std::string::npos);
}

TEST_CASE(
    "identical validation failures are grouped with their affected cases") {
  auto r = result(test_type::valid, verdict::valid, verdict::valid);
  r.syntax_only = true;
  r.validation_failure = "cannot read the DTD: parse: invalid token";
  auto second = r;
  second.id = "y";
  auto summary = format_summary("part", {}, {r, second}, 0);
  CHECK(summary.find("2 cases (x, y): " + r.validation_failure) !=
        std::string::npos);
}
