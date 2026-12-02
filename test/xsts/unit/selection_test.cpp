// Laws of the selection rules (selection.hpp).

#include "selection.hpp"

#include "xsts_generators.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <set>
#include <string>
#include <variant>
#include <vector>

namespace {

  using namespace xb::xsts;

  const configuration config{{"1.1", "XML-1.0"}, {"accepted", "stable"}};

  const std::vector<std::string> supported = {"1.1", "XML-1.0"};
  // Tokens that are not supported, some near a supported token.
  const std::vector<std::string> unsupported = {"1.0",
                                                "full-xpath-in-CTA",
                                                "Unicode_4.0.0",
                                                "1.1x",
                                                "1.10",
                                                "1.1 ",
                                                "xml-1.0",
                                                "",
                                                "1"};

  test_case
  plain_test(test_kind kind, std::string validity) {
    test_case t;
    t.name = "t";
    t.kind = kind;
    t.expected = {{std::move(validity), {}}};
    t.status = "accepted";
    return t;
  }

  test_group
  group_with_schema_test() {
    test_group g;
    g.name = "g";
    g.schema_test = plain_test(test_kind::schema, "valid");
    return g;
  }

  bool
  runs_with(const decision& d, verdict expected) {
    return d == decision{run_test{expected}};
  }

  bool
  skipped_for(const decision& d, skip_reason reason) {
    return d == decision{skip_test{reason}};
  }

  rc::Gen<version_tokens>
  gen_unsupported_tokens() {
    return rc::gen::nonEmpty(
        rc::gen::container<version_tokens>(rc::gen::elementOf(unsupported)));
  }

  rc::Gen<version_tokens>
  gen_tokens() {
    return rc::gen::container<version_tokens>(rc::gen::oneOf(
        rc::gen::elementOf(supported), rc::gen::elementOf(unsupported)));
  }

  rc::Gen<std::string>
  gen_validity() {
    return rc::gen::element<std::string>("valid", "invalid", "indeterminate",
                                         "not_checked", "");
  }

  rc::Gen<std::string>
  gen_status() {
    return rc::gen::element<std::string>("", "accepted", "stable", "queried",
                                         "submitted");
  }

  // A test, its group and its set, with random versions, status and
  // expected elements.
  struct scenario {
    test_set set;
    test_group group;
    test_case test;
  };

  rc::Gen<scenario>
  gen_scenario() {
    return rc::gen::exec([] {
      scenario s;
      s.set.version = *gen_tokens();
      s.group.version = *gen_tokens();
      if (*rc::gen::arbitrary<bool>())
        s.group.schema_test = plain_test(test_kind::schema, "valid");
      s.test.kind = *rc::gen::element(test_kind::schema, test_kind::instance);
      s.test.version = *gen_tokens();
      s.test.status = *gen_status();
      const auto count = *rc::gen::inRange(0, 4);
      for (int i = 0; i < count; ++i)
        s.test.expected.push_back({*gen_validity(), *gen_tokens()});
      return s;
    });
  }

  bool
  applies(const version_tokens& tokens) {
    if (tokens.empty()) return true;
    for (const auto& t : tokens)
      if (config.supported_tokens.count(t) == 1) return true;
    return false;
  }

  bool
  all_supported(const version_tokens& tokens) {
    for (const auto& t : tokens)
      if (config.supported_tokens.count(t) == 0) return false;
    return true;
  }

  // The decision that the rules of selection.hpp give, written again
  // directly from the rules.
  decision
  reference_select(const scenario& s) {
    if (!applies(s.set.version))
      return skip_test{skip_reason::test_set_version};
    if (!applies(s.group.version))
      return skip_test{skip_reason::test_group_version};
    if (!applies(s.test.version)) return skip_test{skip_reason::test_version};
    if (!s.test.status.empty() &&
        config.runnable_statuses.count(s.test.status) == 0)
      return skip_test{skip_reason::status};
    if (!s.group.schema_test) return skip_test{skip_reason::no_schema_test};
    std::vector<std::string> applicable;
    for (const auto& e : s.test.expected)
      if (all_supported(e.version)) applicable.push_back(e.validity);
    if (applicable.empty())
      return skip_test{skip_reason::no_applicable_expected};
    if (applicable.size() > 1)
      return skip_test{skip_reason::ambiguous_expected};
    if (applicable[0] == "valid") return run_test{verdict::valid};
    if (applicable[0] == "invalid") return run_test{verdict::invalid};
    return skip_test{skip_reason::expected_not_valid_or_invalid};
  }

} // namespace

TEST_CASE("A plain test runs with its expected result", "[xsts][selection]") {
  const test_set set;
  const auto group = group_with_schema_test();
  for (const auto kind : {test_kind::schema, test_kind::instance}) {
    CHECK(runs_with(select(set, group, plain_test(kind, "valid"), config),
                    verdict::valid));
    CHECK(runs_with(select(set, group, plain_test(kind, "invalid"), config),
                    verdict::invalid));
  }
}

TEST_CASE("The decision agrees with the rules, in their order",
          "[xsts][selection]") {
  CHECK(rc::check([] {
    const auto s = *gen_scenario();
    RC_ASSERT(select(s.set, s.group, s.test, config) == reference_select(s));
  }));
}

TEST_CASE("The decision does not depend on the order of tokens and expected "
          "elements",
          "[xsts][selection]") {
  CHECK(rc::check([] {
    const auto s = *gen_scenario();
    auto t = s;
    using xb::xsts::testing::shuffled;
    t.set.version = shuffled(s.set.version);
    t.group.version = shuffled(s.group.version);
    t.test.version = shuffled(s.test.version);
    for (auto& e : t.test.expected)
      e.version = shuffled(e.version);
    t.test.expected = shuffled(t.test.expected);
    RC_ASSERT(select(s.set, s.group, s.test, config) ==
              select(t.set, t.group, t.test, config));
  }));
}

TEST_CASE("Only unsupported tokens at a level skip the test; the first level "
          "names the reason",
          "[xsts][selection]") {
  CHECK(rc::check([](bool on_set, bool on_group, bool on_test) {
    RC_PRE(on_set || on_group || on_test);
    test_set set;
    auto group = group_with_schema_test();
    auto test = plain_test(test_kind::schema, "valid");
    if (on_set) set.version = *gen_unsupported_tokens();
    if (on_group) group.version = *gen_unsupported_tokens();
    if (on_test) test.version = *gen_unsupported_tokens();
    const auto reason = on_set     ? skip_reason::test_set_version
                        : on_group ? skip_reason::test_group_version
                                   : skip_reason::test_version;
    RC_ASSERT(skipped_for(select(set, group, test, config), reason));
  }));
}

TEST_CASE("A test without a status runs", "[xsts][selection]") {
  auto test = plain_test(test_kind::schema, "valid");
  test.status.clear();
  CHECK(runs_with(select({}, group_with_schema_test(), test, config),
                  verdict::valid));
}

TEST_CASE("A test with a status that does not run is skipped",
          "[xsts][selection]") {
  auto test = plain_test(test_kind::schema, "valid");
  test.status = "queried";
  CHECK(skipped_for(select({}, group_with_schema_test(), test, config),
                    skip_reason::status));
}

TEST_CASE("A test in a group without a schema test is skipped",
          "[xsts][selection]") {
  for (const auto kind : {test_kind::schema, test_kind::instance})
    CHECK(
        skipped_for(select({}, test_group{}, plain_test(kind, "valid"), config),
                    skip_reason::no_schema_test));
}

TEST_CASE("The expected element whose tokens are all supported applies",
          "[xsts][selection]") {
  auto test = plain_test(test_kind::schema, "valid");
  test.expected = {{"invalid", {"1.0"}},
                   {"valid", {"1.1", "XML-1.0"}},
                   {"invalid", {"1.1", "full-xpath-in-CTA"}}};
  CHECK(runs_with(select({}, group_with_schema_test(), test, config),
                  verdict::valid));
}

TEST_CASE("Each skip reason has its own name", "[xsts][selection]") {
  const std::vector<skip_reason> reasons = {
      skip_reason::test_set_version,
      skip_reason::test_group_version,
      skip_reason::test_version,
      skip_reason::status,
      skip_reason::no_schema_test,
      skip_reason::no_applicable_expected,
      skip_reason::ambiguous_expected,
      skip_reason::expected_not_valid_or_invalid,
      skip_reason::not_for_generated_code,
  };
  std::set<std::string_view> names;
  for (const auto reason : reasons) {
    CHECK_FALSE(to_string(reason).empty());
    names.insert(to_string(reason));
  }
  CHECK(names.size() == reasons.size());
}

TEST_CASE("With only_expected_valid a test that expects invalid is skipped, "
          "and each other decision stays",
          "[xsts][selection]") {
  auto generated = config;
  generated.only_expected_valid = true;
  CHECK(rc::check([generated] {
    const auto s = *gen_scenario();
    const auto plain = select(s.set, s.group, s.test, config);
    const auto restricted = select(s.set, s.group, s.test, generated);
    if (plain == decision{run_test{verdict::invalid}}) {
      RC_ASSERT(skipped_for(restricted, skip_reason::not_for_generated_code));
    } else {
      RC_ASSERT(restricted == plain);
    }
  }));
}

TEST_CASE("The run of generated code selects a schema test and an instance "
          "test that expect valid",
          "[xsts][selection]") {
  auto generated = config;
  generated.only_expected_valid = true;
  const test_set set;
  const auto group = group_with_schema_test();
  for (const auto kind : {test_kind::schema, test_kind::instance}) {
    CHECK(runs_with(select(set, group, plain_test(kind, "valid"), generated),
                    verdict::valid));
    CHECK(
        skipped_for(select(set, group, plain_test(kind, "invalid"), generated),
                    skip_reason::not_for_generated_code));
  }
}
