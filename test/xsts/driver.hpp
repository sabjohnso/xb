#pragma once
/// @file
/// The work of the xb_xsts command: run the test sets of one contributor,
/// and compare the results with the expectations file or write that file.
///
/// main.cpp only reads the arguments, calls run_driver with the xb
/// processor and its configuration, and prints the report.  run_driver does
/// the file I/O, so that the unit tests can check the behavior of the
/// command with a fake processor.
///
/// Laws (unit/driver_test.cpp checks them):
///   - A test set belongs to the contributor when its path in suite.xml,
///     relative to the suite directory, starts with "<contributor>/".
///     run_driver reads only the test sets of the contributor.
///   - Exit status 0: no difference (or the file was written).  1: at least
///     one difference.  2: a file that cannot be read or written, a bad
///     expectations file, or a contributor without a test set.
///   - An expectations file that does not exist has no entries.
///   - After run_driver with write_expectations, a run without it on the
///     same suite has the exit status 0.
///   - run_driver does not throw.  A failure is exit status 2 with a
///     message in the report.

#include "arguments.hpp"
#include "processor.hpp"
#include "selection.hpp"

#include <string>

namespace xb::xsts {

  inline constexpr int exit_match = 0;
  inline constexpr int exit_differences = 1;
  inline constexpr int exit_error = 2;

  struct driver_outcome {
    int exit_status = exit_error;
    std::string report; ///< Text for the standard output.
  };

  /// Runs the tests that `config` selects through `proc`.
  driver_outcome
  run_driver(const driver_options& options, const configuration& config,
             const processor& proc);

} // namespace xb::xsts
