// Laws of the comparison of results with expectations (suite/comparison.hpp).

#include "suite/comparison.hpp"

#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

using namespace xb::suite;
using namespace xb::suite::testing;

namespace {

  // A result type of a suite with more fields than a test_result.
  struct role_result : test_result {
    int role = 0;
  };

  std::vector<role_result>
  with_roles(const std::vector<test_result>& results) {
    std::vector<role_result> derived;
    for (const auto& r : results) {
      role_result d;
      static_cast<test_result&>(d) = r;
      d.role = static_cast<int>(derived.size());
      derived.push_back(d);
    }
    return derived;
  }

} // namespace

TEST_CASE("Results agree with the expectations made from them",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto previous = *gen_expectations_for(results);
    RC_ASSERT(compare(results, expectations_from(results, previous)).empty());
  }));
}

TEST_CASE("A change of one verdict gives exactly one difference",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    auto results = *rc::gen::nonEmpty(gen_results());
    const auto known = expectations_from(results, {});
    const auto index = *rc::gen::inRange<std::size_t>(0, results.size());
    auto& changed = results[index];
    // A change of the expected verdict changes the outcome only when the
    // actual verdict is valid or invalid: not_checked fails against both.
    const bool change_expected =
        *rc::gen::arbitrary<bool>() && changed.actual != verdict::not_checked;
    if (change_expected) {
      changed.expected = changed.expected == verdict::valid ? verdict::invalid
                                                            : verdict::valid;
    } else {
      changed.actual = *rc::gen::suchThat(
          gen_verdict(), [&](verdict v) { return v != changed.actual; });
    }
    const auto differences = compare(results, known);
    RC_ASSERT(differences.size() == 1U);
    RC_ASSERT(differences.front().id == changed.id);
    const auto expected_kind = changed.passed()
                                   ? difference_kind::unexpected_pass
                                   : difference_kind::regression;
    RC_ASSERT(differences.front().kind == expected_kind);
  }));
}

TEST_CASE("Entries for tests that did not run are stale, in the order of "
          "their ids",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    std::set<std::string> ran;
    for (const auto& r : results)
      ran.insert(r.id);
    auto known = expectations_from(results, {});
    const auto stale = *rc::gen::container<std::set<std::string>>(
        rc::gen::suchThat(gen_id(), [&](const std::string& id) {
          return ran.count(id) == 0;
        }));
    for (const auto& id : stale)
      known[id] = known_failure{verdict::invalid, "r"};
    const auto differences = compare(results, known);
    std::vector<std::string> ids;
    for (const auto& d : differences) {
      RC_ASSERT(d.kind == difference_kind::stale_entry);
      RC_ASSERT(d.detail == "the file lists a test that did not run");
      ids.push_back(d.id);
    }
    RC_ASSERT(ids == std::vector<std::string>(stale.begin(), stale.end()));
  }));
}

TEST_CASE("Without expectations each failure is a regression, in order",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    std::vector<std::string> failed;
    for (const auto& r : results)
      if (!r.passed()) failed.push_back(r.id);
    std::vector<std::string> ids;
    for (const auto& d : compare(results, {})) {
      RC_ASSERT(d.kind == difference_kind::regression);
      ids.push_back(d.id);
    }
    RC_ASSERT(ids == failed);
  }));
}

TEST_CASE("Regressions come before stale entries", "[suite][comparison]") {
  test_result r;
  r.id = "z";
  r.expected = verdict::valid;
  r.actual = verdict::invalid;
  const auto differences =
      compare({r}, {{"a", known_failure{verdict::invalid, "r"}}});
  REQUIRE(differences.size() == 2);
  CHECK(differences[0].id == "z");
  CHECK(differences[1].id == "a");
}

TEST_CASE("The detail of a difference names the verdicts",
          "[suite][comparison]") {
  test_result r;
  r.id = "a";
  r.expected = verdict::valid;
  r.actual = verdict::invalid;
  r.detail = "why";
  CHECK(compare({r}, {}).at(0).detail == "expected valid, got invalid: why");
  r.detail.clear();
  CHECK(compare({r}, {}).at(0).detail == "expected valid, got invalid");
  r.actual = verdict::valid;
  CHECK(compare({r}, {{"a", known_failure{verdict::invalid, "x"}}})
            .at(0)
            .detail == "expected valid, got valid");
}

TEST_CASE("The detail of each regression names the verdicts and the detail "
          "of the result",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    auto results = *gen_results();
    for (auto& r : results)
      r.detail = *gen_reason(); // empty, or text with ' ', '#', '/', 'é'
    std::vector<const test_result*> failed;
    for (const auto& r : results)
      if (!r.passed()) failed.push_back(&r);
    const auto differences = compare(results, {});
    RC_ASSERT(differences.size() == failed.size());
    for (std::size_t i = 0; i < failed.size(); ++i) {
      const auto& r = *failed[i];
      auto expected = "expected " + std::string(to_string(r.expected)) +
                      ", got " + std::string(to_string(r.actual));
      if (!r.detail.empty()) expected += ": " + r.detail;
      RC_ASSERT(differences[i].detail == expected);
    }
  }));
}

TEST_CASE("Each kind of difference has a name", "[suite][comparison]") {
  CHECK(to_string(difference_kind::regression) == "regression");
  CHECK(to_string(difference_kind::unexpected_pass) == "unexpected pass");
  CHECK(to_string(difference_kind::stale_entry) == "stale entry");
}

TEST_CASE("The results of a suite with more fields compare as their base "
          "parts",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto previous = *gen_expectations_for(results);
    const auto derived = with_roles(results);
    const auto known = expectations_from(derived, previous);
    RC_ASSERT(known == expectations_from(results, previous));
    RC_ASSERT(compare(derived, known).empty());
    const auto from_derived = compare(derived, previous);
    const auto from_plain = compare(results, previous);
    RC_ASSERT(from_derived.size() == from_plain.size());
    for (std::size_t i = 0; i < from_plain.size(); ++i) {
      RC_ASSERT(from_derived[i].id == from_plain[i].id);
      RC_ASSERT(from_derived[i].kind == from_plain[i].kind);
    }
  }));
}

TEST_CASE("Each difference is one line", "[suite][comparison]") {
  CHECK(format_differences({{"a", difference_kind::regression, "d1"},
                            {"b", difference_kind::stale_entry, "d2"}}) ==
        "regression: a: d1\n"
        "stale entry: b: d2\n");
  CHECK(format_differences({}).empty());
}

TEST_CASE("The differences give one line each, in order",
          "[suite][comparison]") {
  CHECK(rc::check([] {
    const auto differences = compare(*gen_results(), {});
    const auto text = format_differences(differences);
    RC_ASSERT(static_cast<std::size_t>(std::count(text.begin(), text.end(),
                                                  '\n')) == differences.size());
    std::string expected;
    for (const auto& d : differences)
      expected +=
          std::string(to_string(d.kind)) + ": " + d.id + ": " + d.detail + "\n";
    RC_ASSERT(text == expected);
  }));
}
