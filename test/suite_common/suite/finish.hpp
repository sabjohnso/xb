#pragma once
/// @file
/// The end of a run of a suite driver: compare the results with the
/// expectations file, or write that file.  The three suite drivers share it.
/// A driver gives the wording of its summary.
///
/// Laws (unit/finish_test.cpp checks them with a scratch directory):
///   - Exit status 0: no difference (or the file was written).  1: at least
///     one difference.  2: a failure (see guarded).
///   - An expectations file that does not exist has no entries.
///   - In the check mode, the report is the summary with the number of the
///     known failures (the failed results that are not regressions), the
///     extra text, and the differences.
///   - In the write mode, the report is the summary with the number of
///     entries, the extra text, and the line "wrote <file>".  The file has
///     the header and the entries of expectations_from(results, old file).
///   - After a run in the write mode, a run in the check mode with the same
///     results gives the exit status 0.
///   - guarded does not throw.  A std::exception from the body is the exit
///     status 2 and the report "<program>: <what()>".
///   - A bad expectations file gives the exit status 2, with the path of the
///     file in the report.

#include "suite/comparison.hpp"
#include "suite/result.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace xb::suite {

  inline constexpr int exit_match = 0;
  inline constexpr int exit_differences = 1;
  inline constexpr int exit_error = 2;

  struct driver_outcome {
    int exit_status = exit_error;
    std::string report; ///< Text for the standard output.
  };

  struct finish_options {
    std::filesystem::path expectations_file;
    bool write_expectations = false;
    std::string_view header; ///< The comment lines of the file.
  };

  /// The summary of a run, for a number of known failures.
  using summary_function = std::function<std::string(std::size_t)>;

  /// The expectations in `path`, or no entry when the file does not exist.
  /// Throws std::runtime_error, with the path in what(), for a file that
  /// cannot be read or parsed.
  expectations
  load_expectations(const std::filesystem::path& path);

  /// Throws std::exception on a failure: use it inside guarded.
  driver_outcome
  finish_run(const finish_options& options,
             const std::vector<test_result>& results,
             const summary_function& summary, const std::string& extra);

  template <derived_result R>
  driver_outcome
  finish_run(const finish_options& options, const std::vector<R>& results,
             const summary_function& summary, const std::string& extra) {
    return finish_run(options, plain_results(results), summary, extra);
  }

  /// The exception guard of a command: a failure of `body` is the exit
  /// status 2.
  driver_outcome
  guarded(std::string_view program,
          const std::function<driver_outcome()>& body);

} // namespace xb::suite
