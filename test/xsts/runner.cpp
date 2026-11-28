#include "runner.hpp"

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <variant>

namespace xb::xsts {

  namespace {

    // The tests of a group and the decision for each one, in the order of
    // the group: the schema test, then the instance tests.
    struct planned_test {
      const test_case* test;
      decision choice;
    };

    // The tests of a group in their order: the schema test, then the
    // instance tests.
    std::vector<const test_case*>
    tests_of(const test_group& group) {
      std::vector<const test_case*> tests;
      if (group.schema_test) tests.push_back(&*group.schema_test);
      for (const auto& test : group.instance_tests)
        tests.push_back(&test);
      return tests;
    }

    std::vector<planned_test>
    plan_group(const test_set& set, const test_group& group,
               const configuration& config) {
      std::vector<planned_test> plan;
      for (const auto* test : tests_of(group))
        plan.push_back({test, select(set, group, *test, config)});
      return plan;
    }

    bool
    any_runs(const std::vector<planned_test>& plan) {
      return std::any_of(plan.begin(), plan.end(), [](const planned_test& p) {
        return std::holds_alternative<run_test>(p.choice);
      });
    }

    check_outcome
    instance_outcome(const test_case& test, const load_outcome& loaded) {
      if (loaded.schema == nullptr) {
        return {verdict::not_checked,
                "the schema did not load: " + loaded.outcome.detail};
      } else if (test.documents.empty()) {
        return {verdict::not_checked, "the test names no instance document"};
      } else {
        return loaded.schema->check(test.documents.front());
      }
    }

    check_outcome
    actual_outcome(const test_case& test, const load_outcome& loaded) {
      return test.kind == test_kind::schema ? loaded.outcome
                                            : instance_outcome(test, loaded);
    }

    void
    run_group(const test_set& set, std::string_view set_id,
              const test_group& group, const configuration& config,
              const processor& proc, run_report& report) {
      const auto plan = plan_group(set, group, config);
      // A test runs only in a group with a schema test (select skips a test
      // of a group without one), so schema_test has a value here.
      std::optional<load_outcome> loaded;
      if (any_runs(plan)) loaded = proc.load(group.schema_test->documents);
      for (const auto& p : plan) {
        auto id = test_id(set_id, group, *p.test);
        if (const auto* run = std::get_if<run_test>(&p.choice)) {
          auto outcome = actual_outcome(*p.test, *loaded);
          report.results.push_back({std::move(id), run->expected,
                                    outcome.result, std::move(outcome.detail)});
        } else {
          report.skipped.push_back(
              {std::move(id), std::get<skip_test>(p.choice).reason});
        }
      }
    }

    // A fail-fast check: it throws at the first id that an earlier test has.
    void
    require_unique_ids(const test_set& set, std::string_view set_id) {
      std::set<std::string> ids;
      for (const auto& group : set.groups)
        for (const auto* test : tests_of(group)) {
          auto id = test_id(set_id, group, *test);
          if (!ids.insert(id).second)
            throw std::invalid_argument("two tests have the id " + id);
        }
    }

  } // namespace

  std::string
  test_id(std::string_view set_id, const test_group& group,
          const test_case& test) {
    return std::string(set_id) + '#' + group.name + '/' + test.name;
  }

  run_report
  run_test_set(const test_set& set, std::string_view set_id,
               const configuration& config, const processor& proc) {
    require_unique_ids(set, set_id);
    run_report report;
    for (const auto& group : set.groups)
      run_group(set, set_id, group, config, proc, report);
    return report;
  }

} // namespace xb::xsts
