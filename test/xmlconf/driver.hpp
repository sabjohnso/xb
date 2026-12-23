#pragma once
/// @file
/// The command xb_xmlconf_suite.
///
/// Laws (unit/driver_test.cpp checks them with a fake processor):
///   - parse_arguments(render(o)) == o for each options value o whose values
///     do not start with "--".  --suite, --part and --expectations are
///     necessary and take a value. --manifest opts into fixture resolution.
///     --write-expectations is a switch. An
///     unknown argument and a missing value give a message.
///   - run_driver reads "<suite>/xmlconf.xml", selects the tests (catalog.hpp),
///     keeps the tests of the part, and runs them (runner.hpp).
///   - In the check mode, run_driver gives exit_match when compare is empty
///     and exit_differences otherwise, with the summary, the reasons of the
///     mismatches and the differences in the report.
///   - In the write mode, run_driver writes the expectations file from the
///     results, keeps the reasons of the old file, and gives exit_match.
///   - run_driver gives exit_error, with a message, for a file that it
///     cannot read or write, and for a part without selected tests.

#include "processor.hpp"
#include "suite/finish.hpp"

#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace xb::xmlconf_suite {

  using suite::driver_outcome;
  using suite::exit_differences;
  using suite::exit_error;
  using suite::exit_match;

  struct driver_options {
    std::filesystem::path suite; ///< The directory xmlconf.
    std::string part;            ///< The first directory of the test files.
    std::filesystem::path expectations;
    bool write_expectations = false;
    std::filesystem::path manifest = {};

    friend bool
    operator==(const driver_options&, const driver_options&) = default;
  };

  std::string
  usage();

  std::vector<std::string>
  render(const driver_options& options);

  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments);

  driver_outcome
  run_driver(const driver_options& options, const processor& proc);

} // namespace xb::xmlconf_suite
