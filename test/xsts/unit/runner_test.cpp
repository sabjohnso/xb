// Laws of the test-set runner (runner.hpp), with a fake processor.

#include "runner.hpp"

#include "fake_processor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <filesystem>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace {

  namespace fs = std::filesystem;
  using namespace xb::xsts;
  using xb::xsts::testing::fake_processor;

  const configuration config{{"1.1"}, {"accepted"}};

  test_case
  make_test(std::string name, test_kind kind, fs::path document,
            std::string expected, std::string status = "accepted") {
    test_case t;
    t.name = std::move(name);
    t.kind = kind;
    t.documents = {std::move(document)};
    t.expected = {{std::move(expected), {}}};
    t.status = std::move(status);
    return t;
  }

  test_group
  make_group(std::string name, std::optional<test_case> schema_test,
             std::vector<test_case> instance_tests) {
    test_group g;
    g.name = std::move(name);
    g.schema_test = std::move(schema_test);
    g.instance_tests = std::move(instance_tests);
    return g;
  }

  std::vector<std::string>
  ids_of(const run_report& report) {
    std::vector<std::string> ids;
    for (const auto& r : report.results)
      ids.push_back(r.id);
    return ids;
  }

  // A random test set: each group has a schema test or not, and some
  // instance tests.  Each test is runnable or queried.  Each document gets
  // a random verdict.
  struct random_set {
    test_set set;
    std::map<fs::path, verdict> verdicts;
  };

  rc::Gen<random_set>
  gen_random_set() {
    return rc::gen::exec([] {
      random_set r;
      const auto groups = *rc::gen::inRange(0, 5);
      for (int g = 0; g < groups; ++g) {
        test_group group;
        group.name = "g" + std::to_string(g);
        const auto status = [] {
          return *rc::gen::element<std::string>("accepted", "queried");
        };
        const auto add = [&](test_kind kind, const std::string& name) {
          const fs::path doc = group.name + "/" + name;
          r.verdicts[doc] = *rc::gen::element(verdict::valid, verdict::invalid,
                                              verdict::not_checked);
          return make_test(name, kind, doc,
                           *rc::gen::element<std::string>("valid", "invalid"),
                           status());
        };
        if (*rc::gen::arbitrary<bool>())
          group.schema_test = add(test_kind::schema, "s");
        const auto instances = *rc::gen::inRange(0, 4);
        for (int i = 0; i < instances; ++i)
          group.instance_tests.push_back(
              add(test_kind::instance, "i" + std::to_string(i)));
        r.set.groups.push_back(group);
      }
      return r;
    });
  }

} // namespace

TEST_CASE("A test id names the set, the group and the test", "[xsts][runner]") {
  test_group g;
  g.name = "g";
  test_case t;
  t.name = "t";
  CHECK(test_id("ibmMeta/a.testSet", g, t) == "ibmMeta/a.testSet#g/t");
}

TEST_CASE("The runner follows its laws on random test sets", "[xsts][runner]") {
  CHECK(rc::check([] {
    const auto r = *gen_random_set();
    const fake_processor proc(r.verdicts);
    const auto report = run_test_set(r.set, "s", config, proc);

    // Each test is a result or a skip, in the order of the set.
    std::vector<std::string> all;
    std::size_t result_at = 0;
    std::size_t skip_at = 0;
    std::vector<std::vector<fs::path>> expected_loads;
    for (const auto& group : r.set.groups) {
      bool runs = false;
      std::optional<verdict> schema_verdict;
      if (group.schema_test)
        schema_verdict = r.verdicts.at(group.schema_test->documents[0]);
      std::vector<const test_case*> tests;
      if (group.schema_test) tests.push_back(&*group.schema_test);
      for (const auto& t : group.instance_tests)
        tests.push_back(&t);
      for (const auto* t : tests) {
        const auto id = test_id("s", group, *t);
        const bool should_run = group.schema_test && t->status == "accepted";
        if (should_run) {
          runs = true;
          RC_ASSERT(result_at < report.results.size());
          const auto& result = report.results[result_at++];
          RC_ASSERT(result.id == id);
          const auto schema_ok = schema_verdict == verdict::valid;
          const auto actual = t->kind == test_kind::schema ? *schema_verdict
                              : schema_ok ? r.verdicts.at(t->documents[0])
                                          : verdict::not_checked;
          RC_ASSERT(result.actual == actual);
        } else {
          RC_ASSERT(skip_at < report.skipped.size());
          RC_ASSERT(report.skipped[skip_at++].id == id);
        }
      }
      if (runs) expected_loads.push_back(group.schema_test->documents);
    }
    RC_ASSERT(result_at == report.results.size());
    RC_ASSERT(skip_at == report.skipped.size());
    // The schema of a group loads one time when one of its tests runs.
    RC_ASSERT(proc.loads == expected_loads);
  }));
}

TEST_CASE("Each test is a result or a skip, in the order of the set",
          "[xsts][runner]") {
  test_set set;
  set.groups = {
      make_group(
          "g1", make_test("s", test_kind::schema, "a.xsd", "valid"),
          {make_test("i1", test_kind::instance, "a1.xml", "valid"),
           make_test("i2", test_kind::instance, "a2.xml", "invalid", "queried"),
           make_test("i3", test_kind::instance, "a3.xml", "invalid")}),
      make_group("g2", std::nullopt,
                 {make_test("i", test_kind::instance, "b.xml", "valid")}),
  };
  const fake_processor proc({{"a.xsd", verdict::valid},
                             {"a1.xml", verdict::valid},
                             {"a3.xml", verdict::valid}});
  const auto report = run_test_set(set, "s.testSet", config, proc);
  CHECK(ids_of(report) == std::vector<std::string>{"s.testSet#g1/s",
                                                   "s.testSet#g1/i1",
                                                   "s.testSet#g1/i3"});
  REQUIRE(report.skipped.size() == 2);
  CHECK(report.skipped[0].id == "s.testSet#g1/i2");
  CHECK(report.skipped[0].reason == skip_reason::status);
  CHECK(report.skipped[1].id == "s.testSet#g2/i");
  CHECK(report.skipped[1].reason == skip_reason::no_schema_test);

  CHECK(report.results[0].passed());
  CHECK(report.results[1].passed());
  CHECK_FALSE(report.results[2].passed());
  CHECK(report.results[2].expected == verdict::invalid);
  CHECK(report.results[2].actual == verdict::valid);
  CHECK(report.results[2].detail.empty());
}

TEST_CASE("The load gets all documents of the schema test", "[xsts][runner]") {
  auto schema = make_test("s", test_kind::schema, "a.xsd", "valid");
  schema.documents = {"a.xsd", "b.xsd"};
  test_set set;
  set.groups = {make_group("g", schema, {})};
  const fake_processor proc({{"a.xsd", verdict::valid}});
  run_test_set(set, "s.testSet", config, proc);
  CHECK(proc.loads == std::vector<std::vector<fs::path>>{{"a.xsd", "b.xsd"}});
}

TEST_CASE("An instance test runs when the schema test of its group is skipped",
          "[xsts][runner]") {
  test_set set;
  set.groups = {make_group(
      "g", make_test("s", test_kind::schema, "a.xsd", "valid", "queried"),
      {make_test("i", test_kind::instance, "a.xml", "invalid")})};
  const fake_processor proc(
      {{"a.xsd", verdict::valid}, {"a.xml", verdict::invalid}});
  const auto report = run_test_set(set, "s.testSet", config, proc);
  REQUIRE(report.results.size() == 1);
  CHECK(report.results[0].id == "s.testSet#g/i");
  CHECK(report.results[0].passed());
  CHECK(report.results[0].detail == "instance detail");
}

TEST_CASE("An instance test of a schema that did not load is not checked",
          "[xsts][runner]") {
  test_set set;
  set.groups = {
      make_group("g", make_test("s", test_kind::schema, "a.xsd", "valid"),
                 {make_test("i", test_kind::instance, "a.xml", "invalid")})};
  const fake_processor proc({{"a.xsd", verdict::invalid}});
  const auto report = run_test_set(set, "s.testSet", config, proc);
  REQUIRE(report.results.size() == 2);
  CHECK(report.results[0].actual == verdict::invalid);
  CHECK(report.results[0].detail == "schema detail");
  CHECK(report.results[1].actual == verdict::not_checked);
  CHECK(report.results[1].detail == "the schema did not load: schema detail");
}

TEST_CASE("An instance test without a document is not checked",
          "[xsts][runner]") {
  auto instance = make_test("i", test_kind::instance, "", "valid");
  instance.documents.clear();
  test_set set;
  set.groups = {make_group(
      "g", make_test("s", test_kind::schema, "a.xsd", "valid"), {instance})};
  const fake_processor proc({{"a.xsd", verdict::valid}});
  const auto report = run_test_set(set, "s.testSet", config, proc);
  REQUIRE(report.results.size() == 2);
  CHECK(report.results[1].actual == verdict::not_checked);
  CHECK(report.results[1].detail == "the test names no instance document");
}

TEST_CASE("Two tests with the same id are an error", "[xsts][runner]") {
  test_set set;
  set.groups = {
      make_group("a/b", std::nullopt,
                 {make_test("c", test_kind::instance, "x.xml", "valid")}),
      make_group("a", std::nullopt,
                 {make_test("b/c", test_kind::instance, "y.xml", "valid")}),
  };
  CHECK_THROWS_AS(run_test_set(set, "s.testSet", config, fake_processor()),
                  std::invalid_argument);
}
