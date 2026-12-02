#include "driver.hpp"

#include "catalog.hpp"
#include "report.hpp"
#include "runner.hpp"
#include "suite/file_io.hpp"
#include "suite/parallel.hpp"

#include <optional>
#include <stdexcept>

namespace xb::xsts {

  namespace {

    namespace fs = std::filesystem;

    struct located_test_set {
      fs::path path;
      std::string id; ///< The path relative to the suite directory.
    };

    // -- The test sets of the contributor -------------------------------------

    std::vector<located_test_set>
    contributor_test_sets(const driver_options& options) {
      const auto suite_dir = options.suite.lexically_normal();
      const auto prefix = options.contributor + '/';
      std::vector<located_test_set> sets;
      for (const auto& ref :
           parse_suite(suite::read_file(suite_dir / "suite.xml"), suite_dir)) {
        auto id = ref.lexically_relative(suite_dir).generic_string();
        if (id.rfind(prefix, 0) == 0) sets.push_back({ref, std::move(id)});
      }
      if (!sets.empty()) {
        return sets;
      } else {
        throw std::runtime_error(
            "suite.xml has no test set of the contributor " +
            options.contributor);
      }
    }

    // One test set.  A failure names the set by its id.
    identified_test_set
    parse_located(const located_test_set& located) {
      try {
        return {located.id, parse_test_set(suite::read_file(located.path),
                                           located.path.parent_path())};
      } catch (const std::exception& failure) {
        throw std::runtime_error(located.id + ": " + failure.what());
      }
    }

    // All the test sets of the contributor, parsed on `options.jobs` threads,
    // in the order of suite.xml: each job fills its own slot.
    std::vector<identified_test_set>
    parse_contributor(const driver_options& options) {
      const auto located = contributor_test_sets(options);
      std::vector<std::optional<identified_test_set>> slots(located.size());
      suite::parallel_for(located.size(), options.jobs, [&](std::size_t i) {
        slots[i] = parse_located(located[i]);
      });
      std::vector<identified_test_set> sets;
      for (auto& slot : slots)
        sets.push_back(std::move(*slot));
      return sets;
    }

    // One parallel loop over the groups of all the test sets: no thread waits
    // at the end of a set for the slowest group of it.
    run_report
    run_contributor(const driver_options& options, const configuration& config,
                    const processor& proc) {
      return run_test_sets(parse_contributor(options), config, proc,
                           options.jobs);
    }

  } // namespace

  driver_outcome
  run_driver(const driver_options& options, const configuration& config,
             const processor& proc) {
    return suite::guarded("xb_xsts", [&] {
      const auto report = run_contributor(options, config, proc);
      const suite::finish_options finish{options.expectations,
                                         options.write_expectations,
                                         expectations_header};
      return suite::finish_run(
          finish, report.results,
          [&](std::size_t known_failures) {
            return format_summary(options.contributor, report, known_failures);
          },
          "");
    });
  }

} // namespace xb::xsts
