#pragma once
/// @file
/// The command xb_relaxng_suite.
///
/// Laws (unit/driver_test.cpp checks them with a fake processor):
///   - parse_arguments(render(o)) == o for each options value o whose values
///     do not start with "--".  --spectest, --expectations and --work-dir
///     are necessary and take a value.  --write-expectations is a switch.
///     An unknown argument and a missing value give a message.
///   - In the check mode, run_driver gives exit_match when compare is empty
///     and exit_differences otherwise, with the summary and the differences
///     in the report.
///   - In the write mode, run_driver writes the expectations file from the
///     results, keeps the reasons of the old file, and gives exit_match.
///   - run_driver gives exit_error, with a message, for a file that it
///     cannot read or write.

#include "processor.hpp"
#include "suite/finish.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace xb::relaxng_suite {

  using suite::driver_outcome;
  using suite::exit_differences;
  using suite::exit_error;
  using suite::exit_match;

  struct driver_options {
    std::filesystem::path spectest;
    std::filesystem::path expectations;
    std::filesystem::path work_dir; ///< For the files of each test case.
    bool write_expectations = false;

    friend bool
    operator==(const driver_options&, const driver_options&) = default;
  };

  /// The two runs of the suite.  xml checks each case with the schema in
  /// the XML syntax.  compact_syntax writes each correct schema as RNC and
  /// reads it again before it checks the documents (it has no case with an
  /// incorrect schema).
  enum class run_variant { xml, compact_syntax };

  /// The comment lines of the expectations file of a run.
  std::string_view
  expectations_header_of(run_variant variant);

  std::string
  usage();

  std::vector<std::string>
  render(const driver_options& options);

  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments);

  driver_outcome
  run_driver(const driver_options& options, const processor& proc,
             run_variant variant = run_variant::xml);

} // namespace xb::relaxng_suite
