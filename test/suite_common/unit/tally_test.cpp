// Laws of the count of results (suite/tally.hpp).

#include "suite/tally.hpp"

#include "testing/suite_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

using namespace xb::suite;
using namespace xb::suite::testing;

TEST_CASE("The three counts add up to the selected results", "[suite][tally]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto threshold = *rc::gen::inRange<std::size_t>(0, 4);
    const auto count = tally_of(results, [&](const test_result& r) {
      return r.id.size() >= threshold;
    });
    std::size_t selected = 0;
    for (const auto& r : results)
      if (r.id.size() >= threshold) ++selected;
    RC_ASSERT(count.passed + count.failed + count.not_checked == selected);
  }));
}

TEST_CASE("A result that did not pass with not_checked is only not checked",
          "[suite][tally]") {
  const std::vector<test_result> results{
      {"a", verdict::valid, verdict::valid, ""},
      {"b", verdict::valid, verdict::invalid, ""},
      {"c", verdict::invalid, verdict::not_checked, ""},
      {"d", verdict::invalid, verdict::invalid, ""}};
  const auto count = tally_of(results, [](const test_result&) { return true; });
  CHECK(count == tally{2, 1, 1});
}

TEST_CASE("The predicate selects the results", "[suite][tally]") {
  const std::vector<test_result> results{
      {"a", verdict::valid, verdict::valid, ""},
      {"b", verdict::valid, verdict::invalid, ""}};
  CHECK(tally_of(results, [](const test_result& r) { return r.id == "b"; }) ==
        tally{0, 1, 0});
  CHECK(tally_of(results, [](const test_result&) { return false; }) == tally{});
}
