#include "runner.hpp"

#include "suite/parallel.hpp"

#include <algorithm>
#include <iterator>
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

    // One group of one set: the unit of work for the parallel loop.
    struct group_job {
      const test_set* set;
      std::string_view set_id;
      const test_group* group;
    };

    // A fail-fast check: it throws at the first id that an earlier test has.
    void
    require_unique_ids(const std::vector<identified_test_set>& sets) {
      std::set<std::string> ids;
      for (const auto& s : sets)
        for (const auto& group : s.set.groups)
          for (const auto* test : tests_of(group)) {
            auto id = test_id(s.id, group, *test);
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
  run_test_sets(const std::vector<identified_test_set>& sets,
                const configuration& config, const processor& proc,
                std::size_t jobs) {
    require_unique_ids(sets);
    std::vector<group_job> flat;
    for (const auto& s : sets)
      for (const auto& group : s.set.groups)
        flat.push_back({&s.set, s.id, &group});
    std::vector<run_report> parts(flat.size());
    suite::parallel_for(parts.size(), jobs, [&](std::size_t i) {
      run_group(*flat[i].set, flat[i].set_id, *flat[i].group, config, proc,
                parts[i]);
    });
    run_report report;
    for (auto& part : parts) {
      std::move(part.results.begin(), part.results.end(),
                std::back_inserter(report.results));
      std::move(part.skipped.begin(), part.skipped.end(),
                std::back_inserter(report.skipped));
    }
    return report;
  }

  run_report
  run_test_set(const test_set& set, std::string_view set_id,
               const configuration& config, const processor& proc,
               std::size_t jobs) {
    return run_test_sets({{std::string(set_id), set}}, config, proc, jobs);
  }

} // namespace xb::xsts
