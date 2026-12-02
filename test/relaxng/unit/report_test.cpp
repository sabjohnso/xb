// Behavior of the summary and the differences (report.hpp).

#include "report.hpp"

#include "testing/summary_text.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <string>
#include <vector>

namespace {

  using namespace xb::relaxng_suite;

  test_result
  result(check_role role, verdict expected, verdict actual) {
    test_result r;
    r.id = "x";
    r.role = role;
    r.expected = expected;
    r.actual = actual;
    return r;
  }

  const std::vector<test_result> sample{
      result(check_role::incorrect_schema, verdict::invalid, verdict::invalid),
      result(check_role::incorrect_schema, verdict::invalid, verdict::valid),
      result(check_role::correct_schema, verdict::valid, verdict::valid),
      result(check_role::valid_document, verdict::valid, verdict::valid),
      result(check_role::valid_document, verdict::valid, verdict::invalid),
      result(check_role::valid_document, verdict::valid, verdict::not_checked),
      result(check_role::invalid_document, verdict::invalid, verdict::invalid)};

} // namespace

TEST_CASE("count_results counts the passed and the failed of a role",
          "[relaxng][report]") {
  CHECK(count_results(sample, check_role::incorrect_schema) ==
        role_count{1, 1, 0});
  CHECK(count_results(sample, check_role::correct_schema) ==
        role_count{1, 0, 0});
  CHECK(count_results(sample, check_role::valid_document) ==
        role_count{1, 1, 1});
  CHECK(count_results(sample, check_role::invalid_document) ==
        role_count{1, 0, 0});
}

namespace {

  using xb::suite::testing::lines_of;
  using xb::suite::testing::numbers_in;

  const std::vector<check_role> roles{
      check_role::incorrect_schema, check_role::correct_schema,
      check_role::valid_document, check_role::invalid_document};

  // Results with a random role.  The suite expects valid or invalid; the
  // processor can also give not_checked.
  rc::Gen<std::vector<test_result>>
  gen_results() {
    return rc::gen::container<std::vector<test_result>>(rc::gen::exec([] {
      test_result r;
      r.id = "x";
      r.role = *rc::gen::elementOf(roles);
      r.expected = *rc::gen::element(verdict::valid, verdict::invalid);
      r.actual = *rc::gen::element(verdict::valid, verdict::invalid,
                                   verdict::not_checked);
      return r;
    }));
  }

  std::size_t
  total(const role_count& count) {
    return count.passed + count.failed + count.not_checked;
  }

} // namespace

TEST_CASE("the three counts of a role add up to its results, and a passed "
          "result is only in the first",
          "[relaxng][report][property]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    std::size_t all = 0;
    for (const auto role : roles) {
      const auto count = count_results(results, role);
      std::size_t in_role = 0;
      std::size_t passed = 0;
      std::size_t not_checked = 0;
      for (const auto& r : results) {
        if (r.role == role) {
          ++in_role;
          passed += r.expected == r.actual;
          not_checked += r.actual == verdict::not_checked;
        }
      }
      RC_ASSERT(total(count) == in_role);
      RC_ASSERT(count.passed == passed);
      // The expected verdict is never not_checked, so each result with the
      // actual verdict not_checked is not a pass.
      RC_ASSERT(count.not_checked == not_checked);
      all += total(count);
    }
    RC_ASSERT(all == results.size());
  }));
}

TEST_CASE("the summary shows the counts of count_results, in the order of "
          "the roles",
          "[relaxng][report][property]") {
  CHECK(rc::check([] {
    const auto results = *gen_results();
    const auto cases = *rc::gen::inRange<std::size_t>(0, 500);
    const auto known = *rc::gen::inRange<std::size_t>(0, 500);
    const auto lines = lines_of(format_summary(cases, results, known));
    RC_ASSERT(lines.size() == 6U);
    RC_ASSERT(numbers_in(lines[0]) == std::vector<std::size_t>{cases});
    for (std::size_t i = 0; i < roles.size(); ++i) {
      const auto count = count_results(results, roles[i]);
      RC_ASSERT(numbers_in(lines[i + 1]) ==
                (std::vector<std::size_t>{count.passed, count.failed,
                                          count.not_checked}));
    }
    RC_ASSERT(numbers_in(lines[5]) == std::vector<std::size_t>{known});
  }));
}

TEST_CASE("the summary has one line for each count", "[relaxng][report]") {
  CHECK(format_summary(5, sample, 3) ==
        "test cases: 5\n"
        "incorrect schemas: 1 refused, 1 not refused, 0 not checked\n"
        "correct schemas: 1 loaded, 0 not loaded, 0 not checked\n"
        "valid documents: 1 accepted, 1 refused, 1 not checked\n"
        "invalid documents: 1 refused, 0 accepted, 0 not checked\n"
        "known failures: 3\n");
}
