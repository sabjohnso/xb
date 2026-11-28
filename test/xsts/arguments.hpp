#pragma once
/// @file
/// The command-line arguments of xb_xsts.
///
/// Laws (unit/arguments_test.cpp checks them):
///   - parse_arguments(render(o)) == o for each options value o whose
///     values do not start with "--".
///   - Each of --suite, --contributor and --expectations is necessary and
///     takes a value that does not start with "--".  A flag that is given
///     two times, an unknown argument and a missing value give a message
///     that names the flag or the argument.
///   - usage() names each flag.

#include <filesystem>
#include <string>
#include <variant>
#include <vector>

namespace xb::xsts {

  struct driver_options {
    std::filesystem::path suite; ///< The directory of suite.xml.
    std::string contributor;
    std::filesystem::path expectations;
    bool write_expectations = false;

    friend bool
    operator==(const driver_options&, const driver_options&) = default;
  };

  /// The usage text of the command.
  std::string
  usage();

  /// The options that `arguments` (without the program name) give, or a
  /// message that says what is wrong.
  std::variant<driver_options, std::string>
  parse_arguments(const std::vector<std::string>& arguments);

} // namespace xb::xsts
