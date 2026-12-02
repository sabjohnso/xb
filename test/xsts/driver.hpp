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
///   - run_driver gives the same report for each options.jobs: it parses all
///     the test sets of the contributor first, and runs that number of
///     groups of any set at the same time (runner.hpp, run_test_sets).
///   - run_driver does not throw.  A failure is exit status 2 with a
///     message in the report.

#include "arguments.hpp"
#include "processor.hpp"
#include "selection.hpp"
#include "suite/finish.hpp"

#include <string_view>

namespace xb::xsts {

  using suite::driver_outcome;
  using suite::exit_differences;
  using suite::exit_error;
  using suite::exit_match;

  /// The comment lines at the start of an expectations file of the XSTS
  /// run.  The run of the validator and the run of the generated code write
  /// the same text.
  inline constexpr std::string_view expectations_header =
      "# Tests of the W3C XML Schema Test Suite that xb fails.\n"
      "# Each line: <test id> TAB <verdict of xb> TAB <reason>.\n"
      "# xb_xsts --write-expectations writes this file.  Edit only the\n"
      "# reasons.\n";

  /// Runs the tests that `config` selects through `proc`.
  driver_outcome
  run_driver(const driver_options& options, const configuration& config,
             const processor& proc);

} // namespace xb::xsts
