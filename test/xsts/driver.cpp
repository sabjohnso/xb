#include "driver.hpp"

#include "catalog.hpp"
#include "comparison.hpp"
#include "expectations.hpp"
#include "file_io.hpp"
#include "report.hpp"
#include "runner.hpp"

#include <algorithm>
#include <iterator>
#include <stdexcept>

namespace xb::xsts {

  namespace {

    namespace fs = std::filesystem;

    struct located_test_set {
      fs::path path;
      std::string id; ///< The path relative to the suite directory.
    };

    run_report
    run_contributor(const driver_options& options, const configuration& config,
                    const processor& proc);
    expectations
    load_expectations(const fs::path& path);
    driver_outcome
    write_expectations(const driver_options& options, const run_report& report,
                       const expectations& previous);
    driver_outcome
    check_expectations(const driver_options& options, const run_report& report,
                       const expectations& known);

    // -- The test sets of the contributor -------------------------------------

    std::vector<located_test_set>
    contributor_test_sets(const driver_options& options) {
      const auto suite_dir = options.suite.lexically_normal();
      const auto prefix = options.contributor + '/';
      std::vector<located_test_set> sets;
      for (const auto& ref :
           parse_suite(read_file(suite_dir / "suite.xml"), suite_dir)) {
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

    void
    append(run_report& total, run_report part) {
      std::move(part.results.begin(), part.results.end(),
                std::back_inserter(total.results));
      std::move(part.skipped.begin(), part.skipped.end(),
                std::back_inserter(total.skipped));
    }

    run_report
    run_contributor(const driver_options& options, const configuration& config,
                    const processor& proc) {
      run_report total;
      for (const auto& located : contributor_test_sets(options)) {
        const auto set =
            parse_test_set(read_file(located.path), located.path.parent_path());
        append(total, run_test_set(set, located.id, config, proc));
      }
      return total;
    }

    // -- The expectations file ------------------------------------------------

    expectations
    load_expectations(const fs::path& path) {
      if (fs::exists(path)) {
        try {
          return parse_expectations(read_file(path));
        } catch (const std::invalid_argument& e) {
          throw std::runtime_error(path.string() + ": " + e.what());
        }
      } else {
        return {};
      }
    }

    // -- The two modes --------------------------------------------------------

    std::size_t
    failure_count(const run_report& report) {
      return static_cast<std::size_t>(
          std::count_if(report.results.begin(), report.results.end(),
                        [](const test_result& r) { return !r.passed(); }));
    }

    std::size_t
    regression_count(const std::vector<difference>& differences) {
      return static_cast<std::size_t>(std::count_if(
          differences.begin(), differences.end(), [](const difference& d) {
            return d.kind == difference_kind::regression;
          }));
    }

    driver_outcome
    write_expectations(const driver_options& options, const run_report& report,
                       const expectations& previous) {
      const auto entries = expectations_from(report.results, previous);
      write_file(options.expectations, format_expectations(entries));
      return {exit_match,
              format_summary(options.contributor, report, entries.size()) +
                  "wrote " + options.expectations.string() + "\n"};
    }

    driver_outcome
    check_expectations(const driver_options& options, const run_report& report,
                       const expectations& known) {
      const auto differences = compare(report.results, known);
      const auto known_failures =
          failure_count(report) - regression_count(differences);
      return {differences.empty() ? exit_match : exit_differences,
              format_summary(options.contributor, report, known_failures) +
                  format_differences(differences)};
    }

  } // namespace

  // The exception guard of the command: a failure is exit status 2.
  driver_outcome
  run_driver(const driver_options& options, const configuration& config,
             const processor& proc) {
    try {
      const auto report = run_contributor(options, config, proc);
      const auto known = load_expectations(options.expectations);
      return options.write_expectations
                 ? write_expectations(options, report, known)
                 : check_expectations(options, report, known);
    } catch (const std::exception& e) {
      return {exit_error, "xb_xsts: " + std::string(e.what()) + "\n"};
    }
  }

} // namespace xb::xsts
