#include "suite/finish.hpp"

#include "suite/file_io.hpp"

#include <algorithm>
#include <stdexcept>

namespace xb::suite {

  namespace {

    namespace fs = std::filesystem;

    std::size_t
    failure_count(const std::vector<test_result>& results) {
      return static_cast<std::size_t>(
          std::count_if(results.begin(), results.end(),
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
    write_mode(const finish_options& options,
               const std::vector<test_result>& results,
               const expectations& previous, const summary_function& summary,
               const std::string& extra) {
      const auto entries = expectations_from(results, previous);
      write_file(options.expectations_file,
                 format_expectations(entries, options.header));
      return {exit_match, summary(entries.size()) + extra + "wrote " +
                              options.expectations_file.string() + "\n"};
    }

    driver_outcome
    check_mode(const std::vector<test_result>& results,
               const expectations& known, const summary_function& summary,
               const std::string& extra) {
      const auto differences = compare(results, known);
      const auto known_failures =
          failure_count(results) - regression_count(differences);
      return {differences.empty() ? exit_match : exit_differences,
              summary(known_failures) + extra +
                  format_differences(differences)};
    }

  } // namespace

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

  driver_outcome
  finish_run(const finish_options& options,
             const std::vector<test_result>& results,
             const summary_function& summary, const std::string& extra) {
    const auto known = load_expectations(options.expectations_file);
    return options.write_expectations
               ? write_mode(options, results, known, summary, extra)
               : check_mode(results, known, summary, extra);
  }

  driver_outcome
  guarded(std::string_view program,
          const std::function<driver_outcome()>& body) {
    try {
      return body();
    } catch (const std::exception& e) {
      return {exit_error, std::string(program) + ": " + e.what() + "\n"};
    }
  }

} // namespace xb::suite
