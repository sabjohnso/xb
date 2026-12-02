#pragma once
/// @file
/// The command-line flags of a suite driver.  Each driver has flags with a
/// value (some necessary, some optional) and the switch
/// --write-expectations.
///
/// Laws (unit/flags_test.cpp checks them):
///   - parse_flags gives, for the arguments that name each flag of the
///     specification with a value, in any order, the values of the flags and
///     the state of the switch.
///   - A necessary flag that is missing gives the message
///     "<flags> are necessary", with the flags in the order of the
///     specification, separated by ", " and the last one by " and ".
///   - A flag that is given two times, an unknown argument and a missing
///     value (the end of the arguments, or a next argument that starts with
///     "--") give a message that names the flag or the argument.
///   - render_flags(spec, values, write) gives arguments that parse_flags
///     reads back as the same values and the same switch.

#include <map>
#include <string>
#include <variant>
#include <vector>

namespace xb::suite {

  struct flag_spec {
    std::vector<std::string> necessary; ///< Flags with a value, in order.
    std::vector<std::string> optional;  ///< Flags with a value.
  };

  struct parsed_flags {
    std::map<std::string, std::string> values; ///< By flag.
    bool write_expectations = false;

    friend bool
    operator==(const parsed_flags&, const parsed_flags&) = default;
  };

  /// The flags that `arguments` (without the program name) give, or a
  /// message that says what is wrong.
  std::variant<parsed_flags, std::string>
  parse_flags(const std::vector<std::string>& arguments, const flag_spec& spec);

  /// The arguments for the values and the switch: the flags in the order of
  /// the specification, then "--write-expectations" when `write` is true.
  std::vector<std::string>
  render_flags(const flag_spec& spec,
               const std::map<std::string, std::string>& values, bool write);

} // namespace xb::suite
