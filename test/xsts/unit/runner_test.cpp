// Laws of the test-set runner (runner.hpp), with a fake processor.

#include "runner.hpp"

#include "fake_processor.hpp"

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <map>
#include <mutex>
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

TEST_CASE("The report does not depend on the number of jobs",
          "[xsts][runner]") {
  CHECK(rc::check([] {
    const auto r = *gen_random_set();
    const auto jobs = *rc::gen::inRange<std::size_t>(2, 9);
    const fake_processor serial_proc(r.verdicts);
    const fake_processor parallel_proc(r.verdicts);
    const auto serial = run_test_set(r.set, "s", config, serial_proc, 1);
    const auto parallel = run_test_set(r.set, "s", config, parallel_proc, jobs);
    RC_ASSERT(serial.results.size() == parallel.results.size());
    for (std::size_t i = 0; i < serial.results.size(); ++i) {
      RC_ASSERT(serial.results[i].id == parallel.results[i].id);
      RC_ASSERT(serial.results[i].actual == parallel.results[i].actual);
      RC_ASSERT(serial.results[i].detail == parallel.results[i].detail);
    }
    RC_ASSERT(serial.skipped.size() == parallel.skipped.size());
    for (std::size_t i = 0; i < serial.skipped.size(); ++i) {
      RC_ASSERT(serial.skipped[i].id == parallel.skipped[i].id);
      RC_ASSERT(serial.skipped[i].reason == parallel.skipped[i].reason);
    }
    // Each group loads the same number of times, in total.
    RC_ASSERT(serial_proc.loads.size() == parallel_proc.loads.size());
  }));
}

namespace {

  void
  require_same_report(const run_report& a, const run_report& b) {
    RC_ASSERT(a.results.size() == b.results.size());
    for (std::size_t i = 0; i < a.results.size(); ++i) {
      RC_ASSERT(a.results[i].id == b.results[i].id);
      RC_ASSERT(a.results[i].expected == b.results[i].expected);
      RC_ASSERT(a.results[i].actual == b.results[i].actual);
      RC_ASSERT(a.results[i].detail == b.results[i].detail);
    }
    RC_ASSERT(a.skipped.size() == b.skipped.size());
    for (std::size_t i = 0; i < a.skipped.size(); ++i) {
      RC_ASSERT(a.skipped[i].id == b.skipped[i].id);
      RC_ASSERT(a.skipped[i].reason == b.skipped[i].reason);
    }
  }

  // A processor whose load waits, with a time limit, until two loads are
  // inside at the same time.
  class meeting_processor final : public processor {
  public:
    load_outcome
    load(const std::vector<fs::path>&) const override {
      std::unique_lock<std::mutex> lock(mutex_);
      ++inside_;
      most_ = std::max(most_, inside_);
      both_inside_.notify_all();
      both_inside_.wait_for(lock, std::chrono::seconds(2),
                            [&] { return inside_ == 2; });
      --inside_;
      return {{verdict::valid, ""}, nullptr};
    }

    int
    most() const {
      return most_;
    }

  private:
    mutable std::mutex mutex_;
    mutable std::condition_variable both_inside_;
    mutable int inside_ = 0;
    mutable int most_ = 0;
  };

} // namespace

TEST_CASE("The report of several sets is the reports of the sets one after "
          "the other, for each number of jobs",
          "[xsts][runner][property]") {
  CHECK(rc::check([] {
    const auto first = *gen_random_set();
    const auto second = *gen_random_set();
    auto verdicts = first.verdicts;
    for (const auto& [file, v] : second.verdicts)
      verdicts[file] = v;
    const auto jobs = *rc::gen::inRange<std::size_t>(1, 9);
    const fake_processor together_proc(verdicts);
    const fake_processor apart_proc(verdicts);
    const auto together =
        run_test_sets({{"a.testSet", first.set}, {"b.testSet", second.set}},
                      config, together_proc, jobs);
    auto apart = run_test_set(first.set, "a.testSet", config, apart_proc);
    const auto rest = run_test_set(second.set, "b.testSet", config, apart_proc);
    apart.results.insert(apart.results.end(), rest.results.begin(),
                         rest.results.end());
    apart.skipped.insert(apart.skipped.end(), rest.skipped.begin(),
                         rest.skipped.end());
    require_same_report(together, apart);
    RC_ASSERT(together_proc.loads.size() == apart_proc.loads.size());
  }));
}

TEST_CASE("Groups of two different sets run at the same time",
          "[xsts][runner]") {
  // Each set has one group.  A run of the sets one after the other never has
  // two loads inside.
  const auto set = [](const std::string& name) {
    test_set s;
    s.groups = {make_group(
        name, make_test("s", test_kind::schema, name + ".xsd", "valid"), {})};
    return s;
  };
  const meeting_processor proc;
  const auto report = run_test_sets(
      {{"a.testSet", set("a")}, {"b.testSet", set("b")}}, config, proc, 2);
  CHECK(proc.most() == 2);
  CHECK(report.results.size() == 2);
}

TEST_CASE("A set with two tests of the same id is an error before any test "
          "runs, also in a later set",
          "[xsts][runner]") {
  test_set good;
  good.groups = {
      make_group("g", make_test("s", test_kind::schema, "a.xsd", "valid"), {})};
  test_set bad;
  bad.groups = {
      make_group("a/b", std::nullopt,
                 {make_test("c", test_kind::instance, "x.xml", "valid")}),
      make_group("a", std::nullopt,
                 {make_test("b/c", test_kind::instance, "y.xml", "valid")}),
  };
  const fake_processor proc({{"a.xsd", verdict::valid}});
  CHECK_THROWS_AS(
      run_test_sets({{"g.testSet", good}, {"b.testSet", bad}}, config, proc),
      std::invalid_argument);
  CHECK(proc.loads.empty());
}

TEST_CASE("Two sets with the same set id and the same test names are an "
          "error",
          "[xsts][runner]") {
  test_set one;
  one.groups = {
      make_group("g", std::nullopt,
                 {make_test("t", test_kind::instance, "x.xml", "valid")})};
  const test_set two = one;
  const fake_processor proc({{"x.xml", verdict::valid}});
  CHECK_THROWS_AS(run_test_sets({{"same.testSet", one}, {"same.testSet", two}},
                                config, proc),
                  std::invalid_argument);
  CHECK(proc.loads.empty());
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
